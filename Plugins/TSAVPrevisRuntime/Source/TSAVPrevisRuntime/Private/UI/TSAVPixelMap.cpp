// Copyright TSAV. All Rights Reserved.
#include "UI/TSAVPixelMap.h"
#include "Scene/TSAVBackdrop.h"
#include "UI/TSAVCalculation.h"
#include "UI/TSAVDialogStyle.h"
#include "Engine/GameViewportClient.h"
#include "Engine/World.h"
#include "Framework/Application/SlateApplication.h"
#include "Rendering/DrawElements.h"
#include "Styling/CoreStyle.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SCheckBox.h"
#include "Widgets/Input/SNumericEntryBox.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SScrollBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SCompoundWidget.h"
#include "Widgets/SLeafWidget.h"
#include "Widgets/Text/STextBlock.h"
#if !UE_BUILD_SHIPPING
#include "ProceduralMeshComponent.h"
#endif

namespace TSAVPixelMap
{
	using namespace TSAVDialog;
	const FLinearColor Warning(.98f,.32f,.13f);

	// The editor works entirely in absolute source pixels. Only the accepted draft
	// is translated back to a movable screen origin and relative cabinet offsets.
	struct FMap
	{
		FTSAVBackdropSpec Draft;
		FIntPoint Size, Pixels;
		TArray<FIntPoint> Points;
		TArray<bool> Selected;
		int32 Anchor=INDEX_NONE;
		bool bSnap=true;
		struct FSnapshot { FIntPoint Size; TArray<FIntPoint> Points; };
		TArray<FSnapshot> History;

		explicit FMap(const FTSAVBackdropSpec& Input) : Draft(Input), Size(Input.CanvasResolution),
			Pixels(Input.PanelResolutionX,Input.PanelResolutionY)
		{
			if (!Input.bUseCanvasMapping)
				Size=FIntPoint(FMath::Max(Input.Resolution().X,1920),FMath::Max(Input.Resolution().Y,1080));
			Size.X=FMath::Max(1,Size.X);
			Size.Y=FMath::Max(1,Size.Y);
			const int32 N=Input.Columns*Input.Rows;
			Selected.Init(false,N);
			for (int32 I=0; I<N; ++I)
			{
				Points.Add(Input.CanvasPosition+(Input.CabinetPixelOffsets.Num()==N?Input.CabinetPixelOffsets[I]:Regular(I)));
				if (Anchor==INDEX_NONE && Active(I)) { Anchor=I; Selected[I]=true; }
			}
		}
		bool Active(int32 I) const
		{
			return !Draft.PanelEdgeStyles.IsValidIndex(I) || Draft.PanelEdgeStyles[I]!=ETSAVLEDPanelEdgeStyle::Disabled;
		}
		FIntPoint Regular(int32 I) const
		{
			const int32 C=I%Draft.Columns;
			return {(Draft.bAudienceOrder?C:Draft.Columns-1-C)*Pixels.X,(I/Draft.Columns)*Pixels.Y};
		}
		bool Outside(int32 I) const
		{
			const auto P=Points[I];
			return P.X<0 || P.Y<0 || P.X>Size.X-Pixels.X || P.Y>Size.Y-Pixels.Y;
		}
		int32 Invalid() const
		{
			int32 Errors=0;
			for(int32 I=0; I<Points.Num(); ++I) if (Active(I) && Outside(I)) ++Errors;
			return Errors;
		}
		void Save()
		{
			if (History.Num()>=32) History.RemoveAt(0);
			History.Add(FSnapshot{Size,Points});
		}
		void Undo()
		{
			if (History.IsEmpty()) return;
			Size=History.Last().Size;
			Points=MoveTemp(History.Last().Points);
			History.Pop();
		}
		void Reset(bool bFit)
		{
			Save();
			if (bFit) Size=Draft.Resolution();
			for (int32 I=0; I<Points.Num(); ++I) Points[I]=Regular(I);
		}
		void All()
		{
			for (int32 I=0; I<Points.Num(); ++I) Selected[I]=Active(I);
			Anchor=Selected.IndexOfByKey(true);
		}
		void Select(int32 I,bool bControl,bool bShift)
		{
			const int32 W=Draft.Columns;
			if (bShift && Anchor!=INDEX_NONE)
			{
				for (int32 J=0; J<Points.Num(); ++J)
					Selected[J]=Active(J) && FMath::IsWithinInclusive(J%W,FMath::Min(I%W,Anchor%W),FMath::Max(I%W,Anchor%W))
						&& FMath::IsWithinInclusive(J/W,FMath::Min(I/W,Anchor/W),FMath::Max(I/W,Anchor/W));
				return;
			}
			if (!bControl) Selected.Init(false,Points.Num());
			Selected[I]=!Selected[I];
			Anchor=Selected[I]?I:Selected.IndexOfByKey(true);
		}
		FIntPoint Origin() const
		{
			FIntPoint P(MAX_int32,MAX_int32);
			for (int32 I=0; I<Points.Num(); ++I)
				if (Selected[I]) P=P.ComponentMin(Points[I]);
			return P.X==MAX_int32?FIntPoint::ZeroValue:P;
		}
		void MoveFrom(const TArray<FIntPoint>& Start,FIntPoint Delta)
		{
			for (int32 I=0; I<Points.Num(); ++I)
				if (Selected[I]) Points[I]=Start[I]+Delta;
		}
		void Number(int32 Field,int32 Value)
		{
			if (Field<2)
			{
				if (Size[Field]!=Value) { Save(); Size[Field]=Value; }
			}
			else if (Anchor!=INDEX_NONE)
			{
				FIntPoint Delta=FIntPoint::ZeroValue;
				Delta[Field-2]=Value-Origin()[Field-2];
				if (Delta!=FIntPoint::ZeroValue) { Save(); MoveFrom(History.Last().Points,Delta); }
			}
		}
		void Commit(bool bStretch)
		{
			Draft.bUseCanvasMapping=!bStretch;
			Draft.CanvasResolution=Size;
			const auto Previous=Selected;
			All();
			Draft.CanvasPosition=Origin();
			Selected=Previous;
			bool bRegular=true;
			Draft.CabinetPixelOffsets=Points;
			for (int32 I=0; I<Points.Num(); ++I)
			{
				Draft.CabinetPixelOffsets[I]-=Draft.CanvasPosition;
				bRegular &= Draft.CabinetPixelOffsets[I]==Regular(I);
			}
			// Preserve explicit coordinates if only blank cabinets extend past
			// the input. The compact format checks the entire rectangular wall.
			if (bRegular && int64(Draft.CanvasPosition.X)+int64(Draft.Columns)*Pixels.X<=Size.X &&
				int64(Draft.CanvasPosition.Y)+int64(Draft.Rows)*Pixels.Y<=Size.Y)
				Draft.CabinetPixelOffsets.Reset();
		}
	};

	class SLayout final : public SLeafWidget
	{
		TSharedPtr<FMap> Model;
		bool bPhysical=false, bReadOnly=false;
		FVector2D Start;
		double DragScale=1.;
		bool bMoved=false;
		TArray<FIntPoint> DragStart;
		int32 Clicked=INDEX_NONE;

		double Scale(const FGeometry& Geometry,FVector2D& Offset) const
		{
			const FVector2D Bounds(Geometry.GetLocalSize());
			const FVector2D Canvas(bPhysical?Model->Draft.Resolution():Model->Size);
			const double S=FMath::Max(.000001,FMath::Min((Bounds.X-12.)/Canvas.X,(Bounds.Y-12.)/Canvas.Y));
			Offset=(Bounds-Canvas*S)*.5;
			return S;
		}
		FIntPoint Position(int32 I) const { return bPhysical?Model->Regular(I):Model->Points[I]; }
	public:
		SLATE_BEGIN_ARGS(SLayout) : _Physical(false),_ReadOnly(false) {}
			SLATE_ARGUMENT(TSharedPtr<FMap>,Model)
			SLATE_ARGUMENT(bool,Physical)
			SLATE_ARGUMENT(bool,ReadOnly)
		SLATE_END_ARGS()

		void Construct(const FArguments& A)
		{
			Model=A._Model;
			bPhysical=A._Physical;
			bReadOnly=A._ReadOnly;
			SetClipping(EWidgetClipping::ClipToBounds);
			if (bReadOnly) SetVisibility(EVisibility::HitTestInvisible);
			else ForceVolatile(true);
		}
		virtual FVector2D ComputeDesiredSize(float) const override { return FVector2D(160,115); }
		virtual int32 OnPaint(const FPaintArgs&,const FGeometry& G,const FSlateRect&,FSlateWindowElementList& List,
			int32 Z,const FWidgetStyle&,bool) const override
		{
			FVector2D Base;
			const double S=Scale(G,Base);
			const auto Box=[&](int32 Layer,FVector2D At,FVector2D Extent,FLinearColor Tint)
			{
				FSlateDrawElement::MakeBox(List,Layer,G.ToPaintGeometry(FVector2f(Extent),FSlateLayoutTransform(FVector2f(At))),
					FCoreStyle::Get().GetBrush("WhiteBrush"),ESlateDrawEffect::None,Tint);
			};
			const FVector2D Size=FVector2D(bPhysical?Model->Draft.Resolution():Model->Size)*S;
			Box(Z,Base-FVector2D(1,1),Size+FVector2D(2,2),Muted);
			Box(Z+1,Base,Size,Chrome);
			const FVector2D Cell=FVector2D(Model->Pixels)*S;
			const FVector2D Pad=FVector2D(1,1)*FMath::Min(.8,Cell.GetMin()*.07);
			const int32 W=Model->Draft.Columns;
			for (int32 I=0; I<Model->Points.Num(); ++I)
			{
				if (!Model->Active(I)) continue;
				const FVector2D P=Base+FVector2D(Position(I))*S;
				if (P.X+Cell.X<0 || P.X>G.GetLocalSize().X || P.Y+Cell.Y<0 || P.Y>G.GetLocalSize().Y) continue;
				const bool bPicked=!bReadOnly && Model->Selected[I];
				const FIntPoint Link=Model->Draft.CabinetDataLinks.IsValidIndex(I)?Model->Draft.CabinetDataLinks[I]:FIntPoint::ZeroValue;
				const bool bBad=Model->Outside(I);
				const int32 Level=Z+(bPicked?5:2);
				const FLinearColor Fill=Link.X>0 ? FLinearColor::MakeFromHSV8(uint8(uint32(Link.X)*67),185,125) : Action;
				Box(Level,P+Pad,Cell-Pad*2.,bBad?Warning:(bPicked?Accent:Fill));
				if (Cell.X<25 || Cell.Y<15) continue;
				const bool bDetail=Cell.X>53 && Cell.Y>32;
				FString Caption=bDetail ? FString::Printf(TEXT("R%d C%d"),I/W+1,I%W+1) : FString::FromInt(I+1);
				if (bDetail && Link.X>0) Caption+=FString::Printf(TEXT("\nP%d.%d"),Link.X,Link.Y);
				const FVector2D TextSize=FVector2D(bDetail?42:22,bDetail && Link.X>0 ? 27:13);
				FSlateDrawElement::MakeText(List,Level+1,G.ToPaintGeometry(FVector2f(Cell),FSlateLayoutTransform(FVector2f(P+(Cell-TextSize)*.5))),
					Caption,FCoreStyle::GetDefaultFontStyle(TEXT("Bold"),9),ESlateDrawEffect::None,bPicked||bBad?Chrome:Label);
			}
			return Z+7;
		}
		virtual FReply OnMouseButtonDown(const FGeometry& G,const FPointerEvent& E) override
		{
			if (E.GetEffectingButton()!=EKeys::LeftMouseButton || bReadOnly) return FReply::Unhandled();
			FVector2D Base;
			DragScale=Scale(G,Base);
			Start=G.AbsoluteToLocal(E.GetScreenSpacePosition());
			const FVector2D At=(Start-Base)/DragScale;
			int32 Hit=INDEX_NONE;
			for (int32 I=0; I<Model->Points.Num(); ++I)
			{
				const auto UV=At-FVector2D(Position(I));
				if (Model->Active(I) && UV.X>=0 && UV.Y>=0 && UV.X<Model->Pixels.X && UV.Y<Model->Pixels.Y)
				{
					Hit=I;
					if (Model->Selected[I]) break;
				}
			}
			if (Hit==INDEX_NONE) return FReply::Handled();
			if (bPhysical || !Model->Selected[Hit] || E.IsControlDown() || E.IsShiftDown())
				Model->Select(Hit,E.IsControlDown(),E.IsShiftDown());
			if (bPhysical || E.IsControlDown() || E.IsShiftDown()) return FReply::Handled();
			Clicked=Hit;
			bMoved=false;
			DragStart=Model->Points;
			return FReply::Handled().CaptureMouse(SharedThis(this));
		}
		virtual FReply OnMouseMove(const FGeometry& G,const FPointerEvent& E) override
		{
			if (!HasMouseCapture()) return FReply::Unhandled();
			const FVector2D D=(G.AbsoluteToLocal(E.GetScreenSpacePosition())-Start)/DragScale;
			const auto Grid=Model->bSnap?Model->Pixels:FIntPoint(1,1);
			FIntPoint Delta(FMath::RoundToInt(D.X/Grid.X)*Grid.X,FMath::RoundToInt(D.Y/Grid.Y)*Grid.Y);
			if (!bMoved && Delta!=FIntPoint::ZeroValue) { Model->Save(); bMoved=true; }
			if (bMoved) Model->MoveFrom(DragStart,Delta);
			return FReply::Handled();
		}
		virtual FReply OnMouseButtonUp(const FGeometry&,const FPointerEvent& E) override
		{
			if (E.GetEffectingButton()!=EKeys::LeftMouseButton || !HasMouseCapture()) return FReply::Unhandled();
			if (!bMoved && Clicked!=INDEX_NONE) Model->Select(Clicked,false,false);
			DragStart.Reset();
			return FReply::Handled().ReleaseMouseCapture();
		}
	};

	class SEditor final : public SCompoundWidget
	{
		TSharedPtr<FMap> Model;
		TWeakObjectPtr<UGameViewportClient> Viewport;
		TWeakPtr<SWidget> PreviousFocus;
		TFunction<void(const FTSAVBackdropSpec&)> Accepted;
		TSharedRef<STextBlock> Text(const FString& Value,int32 Point=10,FLinearColor Tint=Label,bool bWrap=false) const
		{
			return SNew(STextBlock).Text(FText::FromString(Value)).ColorAndOpacity(Tint)
				.Font(FCoreStyle::GetDefaultFontStyle(Point>=11 ? TEXT("Bold"):TEXT("Regular"),Point)).AutoWrapText(bWrap);
		}
		TSharedRef<SButton> Button(const FString& Caption,TFunction<void()> Fn,bool bPrimary=false)
		{
			return SNew(SButton).ButtonStyle(ButtonStyle()).ButtonColorAndOpacity(bPrimary?Action:Surface)
				.ContentPadding(FMargin(9,6)).HAlign(HAlign_Center)
				.OnClicked_Lambda([Fn=MoveTemp(Fn)](){ Fn(); return FReply::Handled(); })[Text(Caption)];
		}
		TSharedRef<SWidget> Field(const TCHAR* Caption,int32 Index)
		{
			return SNew(SVerticalBox)
			+ SVerticalBox::Slot().AutoHeight().Padding(0,0,0,4)[Text(Caption,10,Muted)]
			+ SVerticalBox::Slot().AutoHeight()[SNew(SNumericEntryBox<int32>).EditableTextBoxStyle(TSAVDialog::NumericStyle()).AllowSpin(false)
				.TypeInterface(MakeShared<TSAVCalc::TInterface<int32>>()).MinValue(Index<2?1:0).MaxValue(1048576)
				.Font(FCoreStyle::GetDefaultFontStyle(TEXT("Bold"),11))
				.IsEnabled_Lambda([this,Index]{return Index<2 || Model->Anchor!=INDEX_NONE;})
				.Value_Lambda([this,Index]()->TOptional<int32>{return Index<2 ? Model->Size[Index] : Model->Origin()[Index-2];})
				.OnValueCommitted_Lambda([this,Index](int32 V,ETextCommit::Type How){if (How!=ETextCommit::OnCleared) Model->Number(Index,V);})];
		}
		void Preset(int32 W,int32 H)
		{
			Model->Save();
			Model->Size=FIntPoint(W,H);
		}
		void Close(bool bAccept,bool bStretch=false)
		{
			if (bAccept && !bStretch && Model->Invalid()) return;
			if (!Viewport.IsValid()) return;
			Viewport->RemoveViewportWidgetContent(SharedThis(this));
			if (PreviousFocus.IsValid()) FSlateApplication::Get().SetKeyboardFocus(PreviousFocus.Pin());
			if (bAccept && Accepted)
			{
				Model->Commit(bStretch);
				Accepted(Model->Draft);
			}
		}
	public:
		SLATE_BEGIN_ARGS(SEditor) {} SLATE_END_ARGS()

		void Construct(const FArguments&,UGameViewportClient* View,const FTSAVBackdropSpec& Initial,
			TFunction<void(const FTSAVBackdropSpec&)> OnApply)
		{
			PreviousFocus=FSlateApplication::Get().GetKeyboardFocusedWidget();
			Model=MakeShared<FMap>(Initial);
			Viewport=View;
			Accepted=MoveTemp(OnApply);
			auto Status=SNew(STextBlock).ColorAndOpacity_Lambda([this]()->FSlateColor{return Model->Invalid()?Warning:Muted;})
				.Text_Lambda([this]
				{
					const int32 Count=Model->Invalid();
					if (Count) return FText::FromString(FString::Printf(TEXT("%d outside input. Select red cabinets in the wall view to reposition them."),Count));
					int32 N=0;
					for (bool On:Model->Selected) if (On) ++N;
					return FText::FromString(FString::Printf(TEXT("%d selected    /    %d x %d px per cabinet    /    %d x %d px input"),
						N,Model->Pixels.X,Model->Pixels.Y,Model->Size.X,Model->Size.Y));
				}).AutoWrapText(true);
			auto Apply=Button(TEXT("Apply pixel map"),[this]{Close(true);},true);
			Apply->SetEnabled(TAttribute<bool>::CreateLambda([this]{return Model->Invalid()==0;}));
			auto Undo=Button(TEXT("Undo"),[this]{Model->Undo();});
			Undo->SetEnabled(TAttribute<bool>::CreateLambda([this]{return !Model->History.IsEmpty();}));
			TSharedRef<SWidget> PanelView=SNew(SVerticalBox)
				+ SVerticalBox::Slot().AutoHeight().Padding(0,0,0,8)
				[
					SNew(SHorizontalBox)
					+ SHorizontalBox::Slot().FillWidth(1).VAlign(VAlign_Center)[Text(TEXT("Processor input"),13)]
					+ SHorizontalBox::Slot().AutoWidth().Padding(4,0)[SNew(SCheckBox)
						.IsChecked_Lambda([this]{return Model->bSnap?ECheckBoxState::Checked:ECheckBoxState::Unchecked;})
						.OnCheckStateChanged_Lambda([this](ECheckBoxState State){Model->bSnap=State==ECheckBoxState::Checked;})
						[Text(TEXT("Snap by cabinet"))]]
					+ SHorizontalBox::Slot().AutoWidth().Padding(4,0)[Button(TEXT("Select all"),[this]{Model->All();})]
					+ SHorizontalBox::Slot().AutoWidth()[Undo]
				]
				+ SVerticalBox::Slot().FillHeight(1)[SNew(SLayout).Model(Model)]
				+ SVerticalBox::Slot().AutoHeight().Padding(0,8,0,0)[Status]
				+ SVerticalBox::Slot().AutoHeight().Padding(0,6,0,0)
					[Text(TEXT("Drag a cabinet to move it. Ctrl adds or removes cabinets. Shift picks a rectangle on the wall. Overlap repeats pixels."),10,Muted,true)];
			TSharedRef<SWidget> Inspector=SNew(SScrollBox)
				+ SScrollBox::Slot()[Text(TEXT("Input raster"),12)]
				+ SScrollBox::Slot().Padding(0,8,0,6)
				[
					SNew(SHorizontalBox)
					+ SHorizontalBox::Slot().FillWidth(1).Padding(0,0,5,0)[Field(TEXT("Width (px)"),0)]
					+ SHorizontalBox::Slot().FillWidth(1)[Field(TEXT("Height (px)"),1)]
				]
				+ SScrollBox::Slot()
				[
					SNew(SHorizontalBox)
					+ SHorizontalBox::Slot().FillWidth(1)[Button(TEXT("720p"),[this]{Preset(1280,720);})]
					+ SHorizontalBox::Slot().FillWidth(1).Padding(5,0)[Button(TEXT("1080p"),[this]{Preset(1920,1080);})]
					+ SHorizontalBox::Slot().FillWidth(1)[Button(TEXT("UHD"),[this]{Preset(3840,2160);})]
				]
				+ SScrollBox::Slot().Padding(0,16,0,6)[Text(TEXT("Wall from the audience"),12)]
				+ SScrollBox::Slot()[SNew(SBox).HeightOverride(154)[SNew(SLayout).Model(Model).Physical(true)]]
				+ SScrollBox::Slot().Padding(0,5,0,6)
					[Text(TEXT("Select here to recover hidden or overlapping cabinets. P and sequence numbers show manual wiring."),10,Muted,true)]
				+ SScrollBox::Slot().Padding(0,8,0,6)[Text(TEXT("Selection origin"),12)]
				+ SScrollBox::Slot()
				[
					SNew(SHorizontalBox)
					+ SHorizontalBox::Slot().FillWidth(1).Padding(0,0,5,0)[Field(TEXT("X from left (px)"),2)]
					+ SHorizontalBox::Slot().FillWidth(1)[Field(TEXT("Y from top (px)"),3)]
				]
				+ SScrollBox::Slot().Padding(0,12,0,4)[Button(TEXT("Reset to regular grid"),[this]{Model->Reset(false);})]
				+ SScrollBox::Slot()[Button(TEXT("Match input to wall pixels"),[this]{Model->Reset(true);})];
			ChildSlot
			[
				SNew(SBorder).BorderImage(FCoreStyle::Get().GetBrush("WhiteBrush")).BorderBackgroundColor(Chrome).Padding(18)
				[
					SNew(SVerticalBox)
					+ SVerticalBox::Slot().AutoHeight().Padding(0,0,0,12)[Text(TEXT("LED pixel map"),18)]
					+ SVerticalBox::Slot().FillHeight(1)
					[
						SNew(SHorizontalBox)
						+ SHorizontalBox::Slot().FillWidth(1).Padding(0,0,12,0)
							[SNew(SBorder).BorderImage(FCoreStyle::Get().GetBrush("WhiteBrush")).BorderBackgroundColor(Panel).Padding(14)[PanelView]]
						+ SHorizontalBox::Slot().AutoWidth()
							[SNew(SBox).WidthOverride(290)[SNew(SBorder).BorderImage(FCoreStyle::Get().GetBrush("WhiteBrush")).BorderBackgroundColor(Panel).Padding(14)[Inspector]]]
					]
					+ SVerticalBox::Slot().AutoHeight().Padding(0,12,0,0)
					[
						SNew(SHorizontalBox)
						+ SHorizontalBox::Slot().FillWidth(1).VAlign(VAlign_Center)[Text(TEXT("Match the input raster to the source for one video pixel per LED."),10,Muted,true)]
						+ SHorizontalBox::Slot().AutoWidth()[Button(TEXT("Stretch full input"),[this]{Close(true,true);})]
						+ SHorizontalBox::Slot().AutoWidth().Padding(8,0)[Button(TEXT("Cancel"),[this]{Close(false);})]
						+ SHorizontalBox::Slot().AutoWidth()[Apply]
					]
				]
			];
		}
		virtual bool SupportsKeyboardFocus() const override { return true; }
		virtual FReply OnMouseButtonDown(const FGeometry&,const FPointerEvent&) override { return FReply::Handled(); }
		virtual FReply OnKeyDown(const FGeometry&,const FKeyEvent& E) override
		{
			if (E.GetKey()==EKeys::Escape) Close(false);
			else if (E.IsControlDown() && E.GetKey()==EKeys::Z) Model->Undo();
			else if (E.IsControlDown() && E.GetKey()==EKeys::A) Model->All();
			return FReply::Handled();
		}
	};
}

void FTSAVPixelMap::Open(UWorld* World,const FTSAVBackdropSpec& Initial,TFunction<void(const FTSAVBackdropSpec&)> OnApply)
{
	auto* View=World?World->GetGameViewport():nullptr;
	if (!View || Initial.Columns<1 || Initial.Rows<1 || Initial.Columns>64 || Initial.Rows>64 ||
		Initial.PanelResolutionX<1 || Initial.PanelResolutionY<1) return;
	auto Editor=SNew(TSAVPixelMap::SEditor,View,Initial,MoveTemp(OnApply));
	View->AddViewportWidgetContent(Editor,410);
	FSlateApplication::Get().SetKeyboardFocus(Editor);
}

TSharedRef<SWidget> FTSAVPixelMap::Preview(const FTSAVBackdropSpec& Initial)
{
	return SNew(TSAVPixelMap::SLayout).Model(MakeShared<TSAVPixelMap::FMap>(Initial)).ReadOnly(true);
}

#if !UE_BUILD_SHIPPING
bool FTSAVPixelMap::Review(ATSAVLEDWall& Wall)
{
	// The configurator test supplies an 8x4 side wall with cabinet 0 blanked.
	const FString Original=Wall.CaptureTSAVState();
	FTSAVBackdropSpec Input;
	Input.ReadFrom(Wall);
	if (Input.Columns!=8 || Input.Rows!=4 || Input.PanelResolutionX!=128 || Input.PanelResolutionY!=128 ||
		!Input.PanelEdgeStyles.IsValidIndex(0) || Input.PanelEdgeStyles[0]!=ETSAVLEDPanelEdgeStyle::Disabled) return false;
	TSAVPixelMap::FMap Map(Input);
	Map.All();
	Map.Number(0,1920);
	Map.Number(1,1080);
	Map.Number(2,96);
	Map.Number(3,72);
	// A disabled cell is excluded from both moves and source bounds checking.
	if (Map.Points[0]!=Map.Regular(0)) return false;
	Map.Points[0]=FIntPoint(3000,2000);
	Map.Select(1,false,false);
	Map.Number(2,1347);
	Map.Number(3,222);
	Map.Number(2,1920);
	if (Map.Invalid()!=1) return false;
	Map.Undo();
	if (Map.Invalid()) return false;
	Map.Commit(false);
	auto Result=Map.Draft;
	Result.CabinetDataLinks.Init(FIntPoint::ZeroValue,32);
	Result.CabinetDataLinks[1]=FIntPoint(2,1);
	Result.ApplyTo(Wall);
	const FString Mapped=Wall.CaptureTSAVState();
	if (!Wall.RestoreTSAVState(Original) || !Wall.CabinetPixelOffsets.IsEmpty() || !Wall.CabinetDataLinks.IsEmpty() ||
		!Wall.RestoreTSAVState(Mapped) || !Wall.IsCanvasMappingValid() || Wall.PanelLinks.Num()!=31 ||
		Wall.PanelLinks[0].GridPosition!=FIntPoint(1,0) ||
		Wall.PanelLinks[0].CanvasPixelPosition!=FIntPoint(1347,222) || Wall.CabinetDataLinks!=Result.CabinetDataLinks ||
		Wall.CabinetPixelOffsets!=Result.CabinetPixelOffsets) return false;
	auto* Mesh=Wall.FindComponentByClass<UProceduralMeshComponent>();
	const auto* Section=Mesh?Mesh->GetProcMeshSection(0):nullptr;
	if (!Section || Section->ProcVertexBuffer.Num()<4) return false;
	FBox2D UV(ForceInit);
	for (int32 I=0; I<4; ++I) UV+=FVector2D(Section->ProcVertexBuffer[I].UV0);
	const FVector2D Resolution(Wall.GetWallResolutionPixels());
	if (!(UV.Min*Resolution+FVector2D(Wall.CanvasPosition)).Equals(FVector2D(1347,222),.01) ||
		!(UV.GetSize()*Resolution).Equals(FVector2D(128,128),.01)) return false;
	// The legacy full-input mode must ignore any stored custom map, including
	// coordinates outside the native raster. Switching it back restores the edit.
	Wall.bUseCanvasMapping=false;
	Wall.RebuildPanelLayout();
	Section=Mesh->GetProcMeshSection(0);
	if (!Section || Section->ProcVertexBuffer.Num()<4 || !Wall.IsCanvasMappingValid()) return false;
	FBox2D FitUV(ForceInit);
	for (int32 I=0; I<4; ++I) FitUV+=FVector2D(Section->ProcVertexBuffer[I].UV0);
	if (!(FitUV.Min*Resolution).Equals(FVector2D(768,0),.01)) return false;
	Result.Resize(9,5);
	return Result.CabinetPixelOffsets.Num()==45 && Result.CabinetPixelOffsets[10]==Map.Draft.CabinetPixelOffsets[9] &&
		Result.CabinetDataLinks[1]==FIntPoint(2,1) && Result.CabinetDataLinks.Last()==FIntPoint::ZeroValue &&
		Wall.RestoreTSAVState(Original);
}
#endif
