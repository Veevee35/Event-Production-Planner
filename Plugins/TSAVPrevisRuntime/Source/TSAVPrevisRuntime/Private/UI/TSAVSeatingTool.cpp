// Copyright TSAV. All Rights Reserved.
#include "UI/TSAVSeatingTool.h"

#include "Components/LineBatchComponent.h"
#include "Core/TSAVUnits.h"
#include "Engine/GameInstance.h"
#include "Engine/GameViewportClient.h"
#include "Engine/LocalPlayer.h"
#include "EngineUtils.h"
#include "Imports/TSAVModel.h"
#include "Imports/TSAVSeatingSurface.h"
#include "Interaction/TSAVCommandSubsystem.h"
#include "Interaction/TSAVModeSubsystem.h"
#include "Cable/TSAVCableSubsystem.h"
#include "UI/TSAVLightPanel.h"
#include "GameFramework/Pawn.h"
#include "Interaction/TSAVPlacement.h"
#include "Interaction/TSAVPlayerController.h"
#include "Interaction/TSAVSceneObjectComponent.h"
#include "Interaction/TSAVSelectionSubsystem.h"
#include "Project/TSAVProjectSubsystem.h"
#include "Scene/TSAVFurnitureCatalog.h"
#include "UI/TSAVDialogStyle.h"
#include "UI/TSAVMeasureField.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SCheckBox.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SScrollBox.h"
#include "Widgets/Layout/SSeparator.h"
#include "Styling/CoreStyle.h"

namespace TSAVSeating
{
	using namespace TSAVFurnish;
	using EKind=ETSAVEventPiece;
	enum class EMode { Fill, Single, Edit };
	enum class EArea { Surface, Corners, Face };

	// Use the same path for the built-in hall and outdoor site. Never project a
	// missed import ray through a stair opening onto the workspace plane.
	static bool PickFloor(UWorld* World,const FVector& Eye,const FVector& Ray,bool bFace,
		FTSAVSeatingSurface& Out,FString& Error)
	{
		if (FTSAVSeatingSurface::HasRoom(World))
			return Out.Pick(World,Eye,Ray,bFace,Error);
		FTransform Frame=FTransform::Identity;
		double X=5000,Y=5000;
		for (TActorIterator<ATSAVEventScenery> It(World);It;++It)
		{
			const auto& Spec=It->GetSettings();
			if (It->IsHidden() || (Spec.Kind!=EKind::Room && Spec.Kind!=EKind::Outdoor)) continue;
			Frame=It->GetActorTransform();
			X=Spec.Depth*.5;
			Y=Spec.Width*.5;
			break;
		}
		const FVector Local=Frame.InverseTransformPosition(Eye),Dir=Frame.InverseTransformVector(Ray);
		if (Dir.Z>=-UE_SMALL_NUMBER || Local.Z<0)
		{
			Error=TEXT("Look down at the floor and click inside the room.");
			return false;
		}
		const FVector P=Local-Dir*(Local.Z/Dir.Z);
		if (FMath::Abs(P.X)>X || FMath::Abs(P.Y)>Y)
		{
			Error=TEXT("Choose a point inside the floor.");
			return false;
		}
		Out.Hit=Frame.TransformPosition(P);
		Out.Normal=Frame.GetUnitAxis(EAxis::Z);
		const FVector A=Frame.TransformPosition(FVector(-X,-Y,0)), B=Frame.TransformPosition(FVector(X,-Y,0));
		const FVector C=Frame.TransformPosition(FVector(X,Y,0)), D=Frame.TransformPosition(FVector(-X,Y,0));
		Out.Triangles={A,B,C,A,C,D};
		return true;
	}

	static UTSAVSelectionSubsystem* Selection(APlayerController* PC)
	{
		return PC && PC->GetLocalPlayer() ? PC->GetLocalPlayer()->GetSubsystem<UTSAVSelectionSubsystem>() : nullptr;
	}

	static ATSAVEventScenery* Selected(APlayerController* PC)
	{
		auto* Service=Selection(PC);
		auto* Actor=Service ? Cast<ATSAVEventScenery>(Service->GetPrimarySelection()) : nullptr;
		if (!IsValid(Actor) || Actor->GetSettings().Kind!=EKind::CustomFurniture || Actor->IsHidden()) return nullptr;
		auto* Tag=Actor->FindComponentByClass<UTSAVSceneObjectComponent>();
		return Tag && !Tag->bLocked ? Actor : nullptr;
	}

	// Keep every contact in the local frame of its bank. This makes repositioning,
	// rotation, duplication and a project reload independent of the source model.
	static bool Add(APlayerController* PC,const TArray<FVector>& Centers,EType Type,const FTSAVSeatingGrid& Grid,double Height)
	{
		if (Centers.IsEmpty() || Centers.Num()>20000 || !IsValid(PC)) return false;
		auto* History=PC->GetGameInstance()->GetSubsystem<UTSAVCommandSubsystem>();
		if (!History) return false;
		TArray<AActor*> Created;
		auto Cancel=[&] { for (auto* Actor:Created) Actor->Destroy(); return false; };
		const FRotator Facing(0,Grid.Yaw,0);
		for (int32 Start=0;Start<Centers.Num();Start+=1500)
		{
			FTSAVEventPieceSettings Spec;
			Spec.Kind=EKind::CustomFurniture;
			Spec.Count=FMath::Min(1500,Centers.Num()-Start);
			Spec.Width=Grid.Width;
			Spec.Depth=Grid.Depth;
			Spec.Height=Height;
			Spec.FurnitureType=Type;
			FBox Bounds(ForceInit);
			for(int32 I=0;I<Spec.Count;++I) Bounds+=Centers[Start+I];
			const FVector Origin=Bounds.GetCenter();
			for(int32 I=0;I<Spec.Count;++I)
				Spec.Contacts.Add(Facing.UnrotateVector(Centers[Start+I]-Origin));
			auto* Actor=PC->GetWorld()->SpawnActor<ATSAVEventScenery>(Origin,Facing);
			if (!Actor) return Cancel();
			Created.Add(Actor);
			if (!Actor->Configure(Spec)) return Cancel();
			auto* Tag=UTSAVSceneObjectComponent::EnsureForActor(Actor);
			Tag->ObjectType=ETSAVObjectType::Scenic;
			Tag->DisplayName=FText::FromString(Spec.Count==1 ? FString(Item(Type).Name) :
				FString::Printf(TEXT("%s  /  %d places"),Item(Type).Name,Spec.Count));
		}
		// The general placement command can nudge groups into a room. A nudge
		// here could push a row off a selected landing, so reject it up front.
		FVector Correction;
		if (!TSAVPlacement::Fit(Created,Correction) || !Correction.IsNearlyZero() ||
			!History->CommitSpawnedActors(Created,FText::FromString(Centers.Num()==1 ? TEXT("Place furniture") : TEXT("Fill seating area"))))
			return Cancel();
		if (auto* Service=Selection(PC)) Service->ReplaceSelection(Created);
		return true;
	}

	class SSeatingPanel final : public SCompoundWidget
	{
	public:
		SLATE_BEGIN_ARGS(SSeatingPanel) {}
		SLATE_END_ARGS()
		void Construct(const FArguments&,APlayerController* InPlayer);
		bool Click(const FVector& From,const FVector& Ray);
		void ClearPreview()
		{
			if (IsValid(Preview.Get())) Preview->Destroy();
			Preview.Reset();
			Lines.Reset();
			Points.Reset();
			Surface=FTSAVSeatingSurface();
			Grid.Bounds=FBox2D(ForceInit);
			bFirst=false;
		}
		TWeakObjectPtr<APlayerController> Player;
		TWeakObjectPtr<UGameViewportClient> Viewport;
#if !UE_BUILD_SHIPPING
		bool Review();
#endif
	private:
		FGuid Session;
		EMode Mode=EMode::Fill;
		EArea Area=EArea::Surface;
		EType Type=EType::Chair;
		FTSAVSeatingGrid Grid;
		FTSAVSeatingSurface Surface;
		FTransform RoomFrame;
		TWeakObjectPtr<ATSAVEventScenery> Editing;
		FVector OriginalSize=FVector::ZeroVector;
		double OriginalYaw=0;
		EType OriginalType=EType::Chair;
		TArray<FVector> Points;
		TWeakObjectPtr<AActor> Preview;
		TWeakObjectPtr<ULineBatchComponent> Lines;
		FString Message;
		double Height=90;
		bool bFirst=false,bExclude=true,bWarning=false,bHasRoom=false;
		int32 Excluded=0;
		void Draw();
		void Recalculate();
		void Apply();
		void RefreshEdit();
		void Switch(EMode Next);
		void Preset(EType Next);
		void Notify(const FString& Text,bool Warning=false) { Message=Text; bWarning=Warning; }
		virtual void Tick(const FGeometry& AllottedGeometry,const double InCurrentTime,const float InDeltaTime) override;
		TSharedRef<SWidget> Button(const TCHAR* Text,TFunction<void()> Action,TFunction<bool()> Active={},TFunction<bool()> Enabled={});
		TSharedRef<SWidget> Caption(const TCHAR* Text,bool bTitle=false);
		TSharedRef<SWidget> Size(const TCHAR* Name,double& Value,double Max=2000,double Min=1);
		template<class T> TSharedRef<SWidget> Number(const TCHAR* Name,T& Value,double Min,double Max);
	};

	static TWeakPtr<SSeatingPanel> Current;

	void SSeatingPanel::Preset(EType Next)
	{
		Type=Next;
		const auto& Shape=Item(Type);
		Grid.Width=Shape.Width;
		Grid.Depth=Shape.Depth;
		Grid.ColumnPitch=Shape.Pitch;
		Grid.RowPitch=Shape.Row;
		Height=Shape.Height;
		Recalculate();
	}

	void SSeatingPanel::RefreshEdit()
	{
		auto* Piece=Selected(Player.Get());
		Editing=Piece;
		if (!Piece) { Notify(TEXT("Select an unlocked custom piece or section in the room or outliner.")); return; }
		const auto& Spec=Piece->GetSettings();
		OriginalSize=FVector(Spec.Width,Spec.Depth,Spec.Height);
		OriginalYaw=Piece->GetActorRotation().Yaw;
		OriginalType=Type=Spec.FurnitureType;
		Grid.ColumnPitch=FMath::Max(Item(Type).Pitch,double(Spec.Width));
		Grid.RowPitch=FMath::Max(Item(Type).Row,double(Spec.Depth));
		Grid.Width=Spec.Width;
		Grid.Depth=Spec.Depth;
		Height=Spec.Height;
		Grid.Yaw=Piece->GetActorRotation().Yaw;
		Notify(FString::Printf(TEXT("%s   /   %d selected in this section"),Item(Type).Name,Spec.Count));
	}

	void SSeatingPanel::Switch(EMode Next)
	{
		ClearPreview();
		Mode=Next;
		Editing.Reset();
		if (Mode==EMode::Edit) { RefreshEdit(); return; }
		if (Mode==EMode::Single) Notify(TEXT("Click a surface to place one item. Click again to place another."));
		else Notify(Area==EArea::Corners ? TEXT("Click two opposite corners on the same floor or landing.") :
			TEXT("Click a surface in the room to preview rows."));
	}

	void SSeatingPanel::Tick(const FGeometry& G,const double Now,const float Delta)
	{
		SCompoundWidget::Tick(G,Now,Delta);
		auto* PC=Player.Get();
		if (!PC) return;
		if (PC->GetGameInstance()->GetSubsystem<UTSAVProjectSubsystem>()->PlanSession!=Session || PC->GetViewTarget()!=PC->GetPawn())
		{
			FTSAVSeatingTool::Close(PC);
			return;
		}
		if (Mode==EMode::Edit)
		{
			auto* Piece=Selected(PC);
			if (Editing.IsStale() || Editing.Get()!=Piece) RefreshEdit();
			else if (Piece)
			{
				const auto& Spec=Piece->GetSettings();
				if (OriginalType!=Spec.FurnitureType || OriginalYaw!=Piece->GetActorRotation().Yaw ||
					OriginalSize!=FVector(Spec.Width,Spec.Depth,Spec.Height)) RefreshEdit();
			}
		}
		if (Surface.Model.IsStale() || (Surface.Model.IsValid() &&
			(!RoomFrame.Equals(Surface.Model->GetActorTransform()) || Surface.Model->IsHidden())))
		{
			ClearPreview();
			Notify(TEXT("Room changed. Pick the surface again."));
		}
	}

	// Exclude occupied space conservatively. Compare against the solid occupied
	// volume of equipment and furniture, not an imported room's overall bounds.
	static TArray<FBox> Obstacles(UWorld* World)
	{
		TArray<FBox> Boxes;
		for (TActorIterator<AActor> It(World);It;++It)
		{
			auto* Info=It->FindComponentByClass<UTSAVSceneObjectComponent>();
			if (!Info || !Info->bVisible || It->IsHidden() || Info->ObjectType==ETSAVObjectType::Venue) continue;
			if (const auto* Scenery=Cast<ATSAVEventScenery>(*It))
			{
				const auto& Spec=Scenery->GetSettings();
				if (Spec.Kind==EKind::Outdoor || Spec.Kind==EKind::Room) continue;
				if (Spec.Kind==EKind::CustomFurniture)
				{
					for (const auto& Point:Spec.Contacts)
					{
						const FVector R(Spec.Depth*.5,Spec.Width*.5,Spec.Height*.5);
						Boxes.Add(FBox::BuildAABB(Point+FVector(0,0,R.Z),R).TransformBy(It->GetActorTransform()));
					}
					continue;
				}
			}
			const FBox B=TSAVPlacement::PhysicalBounds(*It,FTransform::Identity);
			if (B.IsValid) Boxes.Add(B);
		}
		return Boxes;
	}

	static void Avoid(UWorld* World,const FTSAVSeatingGrid& Grid,double Height,TArray<FVector>& Points)
	{
		const auto Boxes=Obstacles(World);
		// Hash both kinds of objects into horizontal strips. A hall-sized bank
		// then checks nearby furniture rather than every chair in the show.
		TMap<int32,TArray<int32>> Bins;
		auto Bin=[](double Pos) { return FMath::Clamp(FMath::FloorToInt(Pos/200.),-2000,2000); };
		for(int32 I=0;I<Boxes.Num();++I)
			for(int32 J=Bin(Boxes[I].Min.X);J<=Bin(Boxes[I].Max.X);++J)
				Bins.FindOrAdd(J).Add(I);
		const auto Fwd=FRotator(0,Grid.Yaw,0).Vector().GetAbs();
		const FVector Extent((Grid.Depth*Fwd.X+Grid.Width*Fwd.Y)*.5,
			(Grid.Width*Fwd.X+Grid.Depth*Fwd.Y)*.5,Height*.5);
		Points.RemoveAll([&](const FVector& P)
		{
			const auto Box=FBox::BuildAABB(P+FVector(0,0,Extent.Z),Extent-FVector(.1));
			for(int32 J=Bin(Box.Min.X);J<=Bin(Box.Max.X);++J)
				if (auto* Nearby=Bins.Find(J))
					for(int32 Index:*Nearby)
						if (Boxes[Index].Intersect(Box)) return true;
			return false;
		});
	}

	bool SSeatingPanel::Click(const FVector& From,const FVector& Ray)
	{
		if (Mode==EMode::Edit) return false;
		auto* PC=Player.Get();
		if (!PC) return false;
		auto* World=PC->GetWorld();
		FString Error;
		FTSAVSeatingSurface Next;
		const bool bManual=Mode==EMode::Single;
		const bool bHit=PickFloor(World,From,Ray,!bManual && (Area==EArea::Face || bFirst),Next,Error);
		if (!bHit)
		{
			Notify(Error,true);
			return true;
		}
		if (bManual)
		{
			auto Footprint=Grid;
			Footprint.Margin=0;
			Footprint.RowPitch=Grid.Depth;
			Footprint.ColumnPitch=Grid.Width;
			TArray<FVector> One;
			if (!Next.Layout(Footprint,One,Error,true))
				Notify(TEXT("Move inward so the entire piece rests on this surface."),true);
			else if (!Add(PC,{Next.Hit},Type,Grid,Height))
				Notify(TEXT("The piece does not fit inside this venue. Try a smaller size or another spot."),true);
			else Notify(FString::Printf(TEXT("%s placed. Click again or choose Edit to resize."),Item(Type).Name));
			return true;
		}
		if (!bFirst)
		{
			ClearPreview();
			Surface=MoveTemp(Next);
			if (Surface.Model.IsValid()) RoomFrame=Surface.Model->GetActorTransform();
			if (Area==EArea::Corners)
			{
				bFirst=true;
				Notify(TEXT("First corner marked. Click the opposite corner on this level."));
				Draw();
				return true;
			}
		}
		else
		{
			if (Next.Model!=Surface.Model || FMath::Abs((Next.Hit-Surface.Hit)|Surface.Normal)>.2)
			{
				Notify(TEXT("Choose the second corner on the same surface."),true);
				return true;
			}
			Grid.Bounds+=FVector2D(Surface.Hit);
			Grid.Bounds+=FVector2D(Next.Hit);
			bFirst=false;
		}
		Recalculate();
		return true;
	}

	void SSeatingPanel::Recalculate()
	{
		if (Mode!=EMode::Fill || Surface.Triangles.IsEmpty() || bFirst) return;
		FString Error;
		Points.Reset();
		auto All=Grid;
		if (bExclude) All.Limit=20000;
		if (!Surface.Layout(All,Points,Error))
		{
			Notify(Error,true);
			Draw();
			return;
		}
		const int32 Count=Points.Num();
		if (bExclude) Avoid(Player->GetWorld(),Grid,Height,Points);
		Excluded=Count-Points.Num();
		if (Points.Num()>Grid.Limit) Points.SetNum(Grid.Limit);
		if (Points.IsEmpty()) Notify(TEXT("No open space. Try a different area or review the obstacle filter."),true);
		else Notify(FString::Printf(TEXT("%d in preview   /   %d obstructed\nSurface at %s   /   %.1f degrees"),Points.Num(),Excluded,
			*TSAVUnits::Length(Surface.Hit.Z,2),FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp(Surface.Normal.Z,0.,1.)))));
		Draw();
	}

	void SSeatingPanel::Draw()
	{
		auto* PC=Player.Get();
		if (!PC) return;
		if (!Lines.IsValid())
		{
			FActorSpawnParameters Params;
			Params.ObjectFlags|=RF_Transient;
			auto* Helper=PC->GetWorld()->SpawnActor<AActor>(Params);
			if (!Helper) return;
			Preview=Helper;
			auto* Component=NewObject<ULineBatchComponent>(Helper);
			Helper->SetRootComponent(Component);
			Component->SetHiddenInSceneCapture(true);
			Component->SetCollisionEnabled(ECollisionEnabled::NoCollision);
			Component->RegisterComponent();
			Lines=Component;
		}
		Lines->Flush();
		TArray<FBatchedLine> Guide;
		auto Line=[&](const FVector& A,const FVector& B,FLinearColor Color,float Width)
		{
			Guide.Emplace(A,B,Color,-1.f,Width,0);
		};
		const auto Blue=FLinearColor(.02f,1.8f,4.f);
		const auto Gold=FLinearColor(4.f,1.3f,.08f);
		// Draw the actual selected geometry without placing helper meshes in saved shows.
		if (!Grid.Bounds.bIsValid && Surface.Triangles.Num()<=24000)
		{
			for(int32 I=0;I<Surface.Triangles.Num();I+=3)
				for(int32 J=0;J<3;++J)
					Line(Surface.Triangles[I+J]+FVector(0,0,1),Surface.Triangles[I+(J+1)%3]+FVector(0,0,1),Blue,1);
		}
		if (Grid.Bounds.bIsValid)
		{
			const auto A=Grid.Bounds.Min,B=Grid.Bounds.Max;
			auto WorldPoint=[&](double X,double Y)
			{
				const auto& N=Surface.Normal;
				return FVector(X,Y,Surface.Hit.Z+2-((X-Surface.Hit.X)*N.X+(Y-Surface.Hit.Y)*N.Y)/N.Z);
			};
			const FVector Corners[]={WorldPoint(A.X,A.Y),WorldPoint(A.X,B.Y),WorldPoint(B.X,B.Y),WorldPoint(B.X,A.Y)};
			for(int32 I=0;I<4;++I) Line(Corners[I],Corners[(I+1)%4],Blue,2);
		}
		Line(Surface.Hit,Surface.Hit+FVector(0,0,55),Gold,3);
		const FRotator Rot(0,Grid.Yaw,0);
		const FVector Forward=Rot.Vector()*Grid.Depth*.46, Side=Rot.RotateVector(FVector(0,Grid.Width*.46,0));
		auto OnPlane=[&](FVector V)
		{
			V.Z=-((V|Surface.Normal)/Surface.Normal.Z);
			return V;
		};
		const FVector F=OnPlane(Forward),R=OnPlane(Side);
		for (const auto& Center:Points)
		{
			const auto C=Center+FVector(0,0,3);
			Line(C-F-R,C+F-R,Blue,1.5f);
			Line(C+F-R,C+F+R,Blue,1.5f);
			Line(C+F+R,C-F+R,Blue,1.5f);
			Line(C-F+R,C-F-R,Gold,2.f);
		}
		Lines->DrawLines(Guide);
	}

	void SSeatingPanel::Apply()
	{
		auto* PC=Player.Get();
		if (!PC) return;
		if (Mode==EMode::Fill)
		{
			if (bFirst || Surface.Triangles.IsEmpty()) return;
			const auto Previous=Points;
			Recalculate();
			if (Points.IsEmpty()) return;
			if (Previous!=Points) { Notify(TEXT("Layout updated. Check the preview and apply again."),true); return; }
			if (!Add(PC,Points,Type,Grid,Height))
			{
				Notify(TEXT("The layout exceeds room bounds. Increase the edge margin or reduce the area."),true);
				return;
			}
			const int32 Count=Points.Num();
			ClearPreview();
			Notify(FString::Printf(TEXT("Placed %d. Pick another area or choose Edit."),Count));
			return;
		}
		if (Mode!=EMode::Edit || !Editing.IsValid() || Selected(PC)!=Editing.Get()) return;
		auto* Piece=Editing.Get();
		auto Spec=Piece->GetSettings();
		const auto Before=Piece->CaptureTSAVState();
		const auto Pose=Piece->GetActorTransform();
		Spec.FurnitureType=Type;
		Spec.Width=Grid.Width;
		Spec.Depth=Grid.Depth;
		Spec.Height=Height;
		auto Rot=Pose.Rotator();
		Rot.Yaw=Grid.Yaw;
		Piece->SetActorRotation(Rot);
		FVector Correction;
		auto* History=PC->GetGameInstance()->GetSubsystem<UTSAVCommandSubsystem>();
		if (!Piece->Configure(Spec) || !TSAVPlacement::Fit({Piece},Correction) || !Correction.IsNearlyZero() ||
			!History->CommitAppliedActorStates({Piece},{Before},FText::FromString(TEXT("Edit furniture")),{Pose}))
		{
			Piece->RestoreTSAVState(Before);
			Piece->SetActorTransform(Pose);
			Notify(TEXT("No change applied. Check the size and clearance."),true);
			return;
		}
		Notify(TEXT("Updated. Select another piece to edit it."));
	}

	TSharedRef<SWidget> SSeatingPanel::Button(const TCHAR* Text,TFunction<void()> Action,TFunction<bool()> Active,TFunction<bool()> Enabled)
	{
		return SNew(SButton).ButtonStyle(TSAVDialog::ButtonStyle()).ContentPadding(FMargin(6,6))
			.HAlign(HAlign_Center).VAlign(VAlign_Center)
			.ButtonColorAndOpacity_Lambda([Active]{return FSlateColor(Active && Active() ? TSAVDialog::Action : TSAVDialog::Surface);})
			.IsEnabled_Lambda([Enabled]{return !Enabled || Enabled();})
			.OnClicked_Lambda([Action]{Action(); return FReply::Handled();})
			[SNew(STextBlock).Font(FCoreStyle::GetDefaultFontStyle("Bold",10))
				.ColorAndOpacity(TSAVDialog::Label).Text(FText::FromString(Text))];
	}

	TSharedRef<SWidget> SSeatingPanel::Caption(const TCHAR* Text,bool bTitle)
	{
		return SNew(STextBlock).Text(FText::FromString(Text)).AutoWrapText(true)
			.Font(FCoreStyle::GetDefaultFontStyle(bTitle ? "Bold" : "Regular",bTitle ? 11 : 10))
			.ColorAndOpacity(bTitle ? TSAVDialog::Label : TSAVDialog::Muted);
	}

	TSharedRef<SWidget> SSeatingPanel::Size(const TCHAR* Name,double& Value,double Max,double Min)
	{
		using namespace TSAVMeasure;
		return SNew(SVerticalBox)
			+SVerticalBox::Slot().AutoHeight().Padding(0,0,0,3)[this->Caption(Name)]
			+SVerticalBox::Slot().AutoHeight()[Input(TSAVMeasure::EKind::DetailCm,Value,Min,Max,[this]{Recalculate();})];
	}

	template<class T> TSharedRef<SWidget> SSeatingPanel::Number(const TCHAR* Name,T& Value,double Min,double Max)
	{
		return SNew(SVerticalBox)
			+SVerticalBox::Slot().AutoHeight().Padding(0,0,0,3)[Caption(Name)]
			+SVerticalBox::Slot().AutoHeight()[SNew(SNumericEntryBox<double>)
				.EditableTextBoxStyle(TSAVDialog::NumericStyle()).TypeInterface(MakeShared<TSAVCalc::TInterface<double>>())
				.MinValue(Min).MaxValue(Max).MaxFractionalDigits(std::is_integral_v<T>?0:2)
				.Value_Lambda([&Value]{return double(Value);})
				.OnValueCommitted_Lambda([this,&Value,Min,Max](double V,ETextCommit::Type)
				{
					if (!FMath::IsFinite(V)) return;
					Value=T(FMath::Clamp(V,Min,Max));
					Recalculate();
				})];
	}

	void SSeatingPanel::Construct(const FArguments&,APlayerController* InPlayer)
	{
		Player=InPlayer;
		Viewport=InPlayer->GetWorld()->GetGameViewport();
		Session=InPlayer->GetGameInstance()->GetSubsystem<UTSAVProjectSubsystem>()->PlanSession;
		bHasRoom=FTSAVSeatingSurface::HasRoom(InPlayer->GetWorld());
		Area=bHasRoom ? EArea::Surface : EArea::Corners;
		Grid.ColumnsPerBlock=12;
		Grid.RowsPerBlock=12;
		Grid.Margin=15;
		Preset(Type);
		Switch(Selected(InPlayer) ? EMode::Edit : EMode::Fill);
		auto Row=[](std::initializer_list<TSharedRef<SWidget>> Cells)
		{
			auto Line=SNew(SHorizontalBox);
			int32 N=0;
			for (const auto& Cell:Cells) Line->AddSlot().FillWidth(1).Padding(N++?6:0,0,0,0)[Cell];
			return Line;
		};
		auto Tab=[this](const TCHAR* Name,EMode Tool)
		{
			return Button(Name,[this,Tool]{Switch(Tool);},[this,Tool]{return Mode==Tool;});
		};
		auto Region=[this](const TCHAR* Name,EArea Method)
		{
			return Button(Name,[this,Method]{Area=Method;Switch(EMode::Fill);},[this,Method]{return Area==Method;},[this,Method]{return Method!=EArea::Face || bHasRoom;});
		};
		auto Choice=[this](EType Kind)
		{
			return Button(Item(Kind).Name,[this,Kind]{Preset(Kind);},[this,Kind]{return Type==Kind;});
		};
		auto Fill=[this]{return Mode==EMode::Fill ? EVisibility::Visible : EVisibility::Collapsed;};
		auto Controls=SNew(SVerticalBox);
		auto AddRow=[&](TSharedRef<SWidget> Widget,float Gap=7)
		{
			Controls->AddSlot().AutoHeight().Padding(0,Gap,0,0)[Widget];
		};
		AddRow(SNew(SVerticalBox).Visibility_Lambda(Fill)
			+SVerticalBox::Slot().AutoHeight()[Caption(TEXT("Pick an area"),true)]
			+SVerticalBox::Slot().AutoHeight().Padding(0,6,0,0)
				[Row({Region(TEXT("Surface"),EArea::Surface),Region(TEXT("Two corners"),EArea::Corners),
					Region(TEXT("Triangle"),EArea::Face)})]
			+SVerticalBox::Slot().AutoHeight().Padding(0,5,0,0)
				[Caption(bHasRoom ? TEXT("Select a floor, ramp or tier. Orange marks the back of each seat.") :
					TEXT("Pick the floor or mark two corners. Import a room to use model faces."))],0);
		AddRow(Caption(TEXT("Furniture"),true),12);
		for(int32 I=0;I<int32(UE_ARRAY_COUNT(Items));I+=2)
			AddRow(Row({Choice(EType(I)),Choice(EType(I+1))}),5);
		AddRow(SNew(STextBlock).Font(FCoreStyle::GetDefaultFontStyle("Bold",11)).ColorAndOpacity(TSAVDialog::Label)
			.Text_Lambda([]{return FText::FromString(FString::Printf(TEXT("Dimensions   /   %s"),TSAVUnits::Feet()?TEXT("inches"):TEXT("cm")));}),12);
		AddRow(Row({Size(TEXT("Width"),Grid.Width),Size(TEXT("Depth"),Grid.Depth),Size(TEXT("Height"),Height,1000)}));
		AddRow(Row({Number(TEXT("Facing (deg)"),Grid.Yaw,-360.,360.),
			Button(TEXT("-90 deg"),[this]{Grid.Yaw=FRotator::NormalizeAxis(Grid.Yaw-90.);Recalculate();}),
			Button(TEXT("+90 deg"),[this]{Grid.Yaw=FRotator::NormalizeAxis(Grid.Yaw+90.);Recalculate();})}));
		AddRow(SNew(SVerticalBox).Visibility_Lambda(Fill)
			+SVerticalBox::Slot().AutoHeight()[Caption(TEXT("Row layout"),true)]
			+SVerticalBox::Slot().AutoHeight().Padding(0,6,0,0)
				[Row({Size(TEXT("Seat centers"),Grid.ColumnPitch,5000),Size(TEXT("Row centers"),Grid.RowPitch,5000),
					Size(TEXT("Edge gap"),Grid.Margin,5000,0)})]
			+SVerticalBox::Slot().AutoHeight().Padding(0,7,0,0)
				[Row({Number(TEXT("Per block"),Grid.ColumnsPerBlock,0,20000),
					Number(TEXT("Rows / block"),Grid.RowsPerBlock,0,20000),Size(TEXT("Aisle"),Grid.Aisle,5000,0)})]
			+SVerticalBox::Slot().AutoHeight().Padding(0,7,0,0)
				[Row({Number(TEXT("Item limit"),Grid.Limit,1,20000),Caption(TEXT("Set block counts to 0 for continuous rows."))})]
			+SVerticalBox::Slot().AutoHeight().Padding(0,9,0,0)
				[SNew(SCheckBox).IsChecked_Lambda([this]{return bExclude ? ECheckBoxState::Checked : ECheckBoxState::Unchecked;})
				.OnCheckStateChanged_Lambda([this](ECheckBoxState State){bExclude=State==ECheckBoxState::Checked;Recalculate();})
				[Caption(TEXT("Skip existing equipment and furniture"))]],12);
		AddRow(SNew(SBox).Visibility_Lambda([this]{return Mode==EMode::Fill ? EVisibility::Collapsed : EVisibility::Visible;})
			[Caption(TEXT("Use the viewer's move and rotate tools to reposition a piece or an entire section after placing it."))],12);
		auto Panel=SNew(SVerticalBox)
			+SVerticalBox::Slot().AutoHeight()[SNew(SHorizontalBox)
				+SHorizontalBox::Slot().FillWidth(1).VAlign(VAlign_Center)
				[SNew(STextBlock).Text(FText::FromString(TEXT("Custom seating"))).Font(FCoreStyle::GetDefaultFontStyle("Bold",15)).ColorAndOpacity(TSAVDialog::Label)]
				+SHorizontalBox::Slot().AutoWidth()[Button(TEXT("Done"),[this]{FTSAVSeatingTool::Close(Player.Get());})]]
			+SVerticalBox::Slot().AutoHeight().Padding(0,10,0,12)
				[Row({Tab(TEXT("Auto fill"),EMode::Fill),Tab(TEXT("Place one"),EMode::Single),Tab(TEXT("Edit"),EMode::Edit)})]
			+SVerticalBox::Slot().FillHeight(1)
				[SNew(SScrollBox)+SScrollBox::Slot().Padding(0,0,5,6)[Controls]]
			+SVerticalBox::Slot().AutoHeight()[SNew(SSeparator)]
			+SVerticalBox::Slot().AutoHeight().Padding(0,10,0,8)[SNew(STextBlock)
				.AutoWrapText(true).Font(FCoreStyle::GetDefaultFontStyle("Regular",10))
				.ColorAndOpacity_Lambda([this]{return FSlateColor(bWarning ? FLinearColor(1,.53f,.2f) : TSAVDialog::Accent);})
				.Text_Lambda([this]{return FText::FromString(Message);})]
			+SVerticalBox::Slot().AutoHeight()[SNew(SBox)
				.Visibility_Lambda([this]{return Mode==EMode::Single ? EVisibility::Collapsed : EVisibility::Visible;})
				[Row({Button(TEXT("Reset"),[this]{Switch(Mode);}),
					Button(TEXT("Apply"),[this]{Apply();},[]{return true;},[this]{return Mode==EMode::Edit ? Editing.IsValid() : !Points.IsEmpty();})})]];
		SetVisibility(EVisibility::SelfHitTestInvisible);
		ChildSlot.HAlign(HAlign_Right).VAlign(VAlign_Fill).Padding(0,43,0,30)
			[SNew(SBox).WidthOverride(368)
			[SNew(SBorder).BorderImage(FCoreStyle::Get().GetBrush("WhiteBrush")).BorderBackgroundColor(FLinearColor(TSAVDialog::Panel.R,TSAVDialog::Panel.G,TSAVDialog::Panel.B))
				.Padding(15)[Panel]]];
	}
}

void FTSAVSeatingTool::Open(APlayerController* PC)
{
	if (!IsValid(PC) || !PC->GetWorld() || !PC->GetWorld()->GetGameViewport()) return;
	if (auto Existing=TSAVSeating::Current.Pin()) Close(Existing->Player.Get());
	if (auto* Editor=Cast<ATSAVPlayerController>(PC))
	{
		if (Editor->IsBlocking()) Editor->EndBlocking(false);
		if (auto* Aim=Editor->GetAimPanel()) Aim->CancelAim();
		if (auto* Cables=PC->GetGameInstance()->GetSubsystem<UTSAVCableSubsystem>(); Cables && Cables->IsRouting()) Cables->Cancel();
		if (auto* Mode=PC->GetGameInstance()->GetSubsystem<UTSAVModeSubsystem>()) Mode->SetMode(ETSAVAppMode::Select);
		if (PC->GetPawn()) PC->SetViewTarget(PC->GetPawn());
	}
	auto Panel=SNew(TSAVSeating::SSeatingPanel,PC);
	PC->GetWorld()->GetGameViewport()->AddViewportWidgetContent(Panel,165);
	TSAVSeating::Current=Panel;
}

bool FTSAVSeatingTool::Close(APlayerController* PC)
{
	auto Panel=TSAVSeating::Current.Pin();
	if (!Panel || Panel->Player.Get()!=PC) return false;
	TSAVSeating::Current.Reset();
	Panel->ClearPreview();
	if (Panel->Viewport.IsValid()) Panel->Viewport->RemoveViewportWidgetContent(Panel.ToSharedRef());
	return true;
}

bool FTSAVSeatingTool::Click(APlayerController* PC)
{
	auto Panel=TSAVSeating::Current.Pin();
	if (!Panel || Panel->Player.Get()!=PC) return false;
	FVector From,Ray;
	return PC->DeprojectMousePositionToWorld(From,Ray) && Panel->Click(From,Ray);
}

#if !UE_BUILD_SHIPPING
bool TSAVSeating::SSeatingPanel::Review()
{
	auto Fail=[this](int32 Step)
	{
		UE_LOG(LogTemp,Error,TEXT("Custom seating check failed at line %d (%s)"),Step,*Message);
		return false;
	};
	auto* PC=Player.Get();
	auto* Commands=PC->GetGameInstance()->GetSubsystem<UTSAVCommandSubsystem>();
	const FVector Down(0,0,-1);
	auto Pick=[&](double X,double Y) {return Click(FVector(X,Y,800),Down);};
	auto Count=[&]()
	{
		int32 Total=0;
		for(TActorIterator<ATSAVEventScenery> It(PC->GetWorld());It;++It)
		{
			if (It->IsHidden()) continue;
			const auto& Spec=It->GetSettings();
			if (Spec.Kind==EKind::Seats) return -1;
			if (Spec.Kind==EKind::CustomFurniture) Total+=Spec.Count;
		}
		return Total;
	};
	if (Count()!=0) return Fail(__LINE__);
	Switch(EMode::Single);
	const EType Samples[]={EType::Sofa,EType::Coffee,EType::Cocktail,EType::Lounge,EType::Stool,EType::Round,EType::Banquet,EType::Chair};
	const FVector2D Where[]={{-1170,0},{-1010,0},{-1100,-410},{-1020,196},{-1170,-410},{-1100,405},{-1420,20},{-1310,40}};
	for(int32 I=0;I<int32(UE_ARRAY_COUNT(Samples));++I)
	{
		Preset(Samples[I]);
		if (!Pick(Where[I].X,Where[I].Y)) return Fail(__LINE__);
		auto* Piece=Selected(PC);
		if (!Piece || Piece->GetSettings().FurnitureType!=Samples[I]) return Fail(__LINE__);
		const auto State=Piece->CaptureTSAVState();
		if (!Piece->RestoreTSAVState(State) || State!=Piece->CaptureTSAVState()) return Fail(__LINE__);
		const FBox B=TSAVPlacement::PhysicalBounds(Piece,FTransform::Identity);
		if (!B.IsValid || !B.GetSize().Equals(FVector(Grid.Depth,Grid.Width,Height),.2) ||
			!FMath::IsNearlyEqual(B.Min.Z,Piece->GetActorLocation().Z,.2)) return Fail(__LINE__);
	}
	Switch(EMode::Edit);
	Height=99;
	Grid.Width=50;
	Grid.Yaw=45;
	Apply();
	if (!Editing.IsValid() || Editing->GetSettings().Height!=99 || !Commands->Undo() ||
		Editing->GetSettings().Height!=90 || !Commands->Redo() || Editing->GetSettings().Width!=50) return Fail(__LINE__);
	Switch(EMode::Fill);
	Preset(EType::Chair);
	Grid.Yaw=0;
	Grid.ColumnsPerBlock=5;
	Area=EArea::Corners;
	Pick(-910,-420);
	Pick(-530,430);
	const int32 Expected=Points.Num();
	if (Expected<6) return Fail(__LINE__);
	Apply();
	if (Count()!=Expected+8 || !Commands->Undo() || Count()!=8 || !Commands->Redo() || Count()!=Expected+8) return Fail(__LINE__);
	Pick(-910,-420);
	Pick(-530,430);
	if (!Points.IsEmpty()) return Fail(__LINE__);
	ClearPreview();
	Pick(-940,-750);
	Pick(-460,-465);
	return !Points.IsEmpty() || Fail(__LINE__);
}

bool FTSAVSeatingTool::Review(APlayerController* PC)
{
	Open(PC);
	auto Panel=TSAVSeating::Current.Pin();
	if (!Panel || !Panel->Review()) return false;
	if (auto* Editor=Cast<ATSAVPlayerController>(PC))
		Editor->ViewFrom(FVector(-1780,-840,840),FVector(-880,40,0));
	return true;
}
#endif
