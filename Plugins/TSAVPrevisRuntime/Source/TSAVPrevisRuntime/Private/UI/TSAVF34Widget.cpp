// Copyright TSAV. All Rights Reserved.
#include "UI/TSAVF34Widget.h"
#include "UI/TSAVCalculation.h"
#include "TSAVMeasureField.h"
#include "Engine/GameInstance.h"
#include "Engine/LocalPlayer.h"
#include "Engine/World.h"
#include "Interaction/TSAVCommandSubsystem.h"
#include "Interaction/TSAVSceneObjectComponent.h"
#include "Interaction/TSAVSelectionSubsystem.h"
#include "Styling/CoreStyle.h"
#include "Rendering/DrawElements.h"
#include "Widgets/SLeafWidget.h"
#include "TSAVDialogStyle.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SComboBox.h"
#include "Widgets/Input/SNumericEntryBox.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SScrollBox.h"
#include "Widgets/Layout/SSpacer.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Text/STextBlock.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(TSAVF34Widget)

namespace TSAVF34UI
{
	const FLinearColor Mint(.14f,.84f,.71f), Dim(.66f,.76f,.86f), Ink(.013f,.024f,.042f), Card(.029f,.05f,.084f);

	// Match the planner's point numbering. Keep this in local top view so
	// turning the assembly doesn't change the reference end.
	class SMotorMap final : public SLeafWidget
	{
	public:
		SLATE_BEGIN_ARGS(SMotorMap) {} SLATE_END_ARGS()
		void Construct(const FArguments&) { ForceVolatile(true); }
		const FTSAVF34Settings* Data=nullptr;
		TFunction<float()> Width;
		virtual FVector2D ComputeDesiredSize(float) const override {return FVector2D(130,105);}
		virtual int32 OnPaint(const FPaintArgs&,const FGeometry& G,const FSlateRect&,
			FSlateWindowElementList& Out,int32 Layer,const FWidgetStyle&,bool) const override
		{
			if (!Data || !Width) return Layer;
			TArray<FVector2f> Run, Points;
			FTSAVF34Catalog::Diagram(*Data,Width(),Run,Points);
			const FVector2f Area(G.GetLocalSize());
			if (Run.Num()<2 || Area.X<34 || Area.Y<34) return Layer;
			FVector2f Low=Run[0], High=Run[0];
			for (auto P : Run)
			{
				Low.X=FMath::Min(Low.X,P.X); Low.Y=FMath::Min(Low.Y,P.Y);
				High.X=FMath::Max(High.X,P.X); High.Y=FMath::Max(High.Y,P.Y);
			}
			const float K=FMath::Min((Area.X-24)/FMath::Max(1.f,High.X-Low.X),
				(Area.Y-24)/FMath::Max(1.f,High.Y-Low.Y));
			auto Map=[&](FVector2f P){ return Area*.5f+(P-(High+Low)*.5f)*K; };
			for (auto& P : Run) P=Map(P);
			FSlateDrawElement::MakeLines(Out,++Layer,G.ToPaintGeometry(),MoveTemp(Run),ESlateDrawEffect::None,Dim,true,3.f);
			const float Space=Points.Num()<2 ? 99.f : (Points[0]-Points[1]).Size()*K;
			const float R=Space<18 ? 4.f : 8.f;
			static const FSlateRoundedBoxBrush Dot(FLinearColor::White,8.f);
			for (int32 I=0; I<Points.Num(); ++I)
			{
				const FVector2f P=Map(Points[I]);
				FSlateDrawElement::MakeBox(Out,Layer+1,G.ToPaintGeometry(FVector2f(2*R,2*R),
					FSlateLayoutTransform(P-FVector2f(R,R))),&Dot,ESlateDrawEffect::None,FLinearColor(1,.62f,.15f));
				if (Space>=18)
					FSlateDrawElement::MakeText(Out,Layer+2,G.ToPaintGeometry(FVector2f(16,16),
						FSlateLayoutTransform(P-FVector2f(I>=9 ? 6.f : 3.f,6.5f))),FString::FromInt(I+1),
						FCoreStyle::GetDefaultFontStyle("Bold",8),ESlateDrawEffect::None,Ink);
			}
			return Layer+2;
		}
	};

	static TSharedRef<STextBlock> Label(FString Text,int Size=10,FLinearColor Color=Dim)
	{
		return SNew(STextBlock).Text(FText::FromString(Text)).ColorAndOpacity(Color).AutoWrapText(true)
			.Font(FCoreStyle::GetDefaultFontStyle(Size>11 ? "Bold" : "Regular",Size));
	}

	static TSharedRef<SButton> Button(FString Text,TFunction<void()> Press,TFunction<bool()> Active={})
	{
		return SNew(SButton).ButtonStyle(TSAVDialog::ButtonStyle()).HAlign(HAlign_Center).ContentPadding(FMargin(8,7))
			.ButtonColorAndOpacity_Lambda([Active] { return Active && Active() ? Mint : FLinearColor(.066f,.113f,.172f); })
			.OnClicked_Lambda([Press] { Press(); return FReply::Handled(); })
			[SNew(STextBlock).Text(FText::FromString(Text)).Font(FCoreStyle::GetDefaultFontStyle("Bold",10))
				.ColorAndOpacity_Lambda([Active] { return FSlateColor(Active && Active() ? Ink : FLinearColor::White); })];
	}

	static TSharedRef<SHorizontalBox> Pair(TSharedRef<SWidget> A,TSharedRef<SWidget> B)
	{
		return SNew(SHorizontalBox)
			+SHorizontalBox::Slot().Padding(0,0,5,0)[A]
			+SHorizontalBox::Slot().Padding(5,0,0,0)[B];
	}

	template<class T>
	static TSharedRef<SWidget> Number(FString Name,T& Value,T Low,T High,TFunction<void()> Changed)
	{
		return SNew(SVerticalBox)
			+SVerticalBox::Slot().AutoHeight().Padding(0,0,0,3)[Label(Name)]
			+SVerticalBox::Slot().AutoHeight()[SNew(SNumericEntryBox<T>).EditableTextBoxStyle(TSAVDialog::NumericStyle()).TypeInterface(MakeShared<TSAVCalc::TInterface<T>>())
				.MinValue(Low).MaxValue(High).MinFractionalDigits(0).MaxFractionalDigits(3)
				.Value_Lambda([&Value]{return Value;})
				.OnValueCommitted_Lambda([&Value,Low,High,Changed](T New,ETextCommit::Type)
				{
					Value = FMath::Clamp(New,Low,High);
					Changed();
				})];
	}

	template<class T>
	static TSharedRef<SWidget> Measure(FString Name,TSAVMeasure::EKind Kind,T& Raw,double Min,double Max,TFunction<void()> Changed)
	{
		return SNew(SVerticalBox)
			+SVerticalBox::Slot().AutoHeight().Padding(0,0,0,3)
				[TSAVMeasure::Caption(Name,Kind)]
			+SVerticalBox::Slot().AutoHeight()[TSAVMeasure::Input(Kind,Raw,Min,Max,Changed)];
	}

	// Keep option storage alive across menu openings, including after a tab switch.
	struct FChoice
	{
		FString Id, Caption;
		const FTSAVF34Part* Part=nullptr;
		float WLLKg=0;
		FText Description() const
		{
			if (Part) return FText::FromString(Part->Label());
			return FText::FromString(WLLKg>0 ? Id+TEXT("    /    ")+TSAVUnits::Weight(WLLKg,1) : Caption);
		}
	};
	using FItem = TSharedPtr<FChoice>;
	static TSharedRef<SWidget> Menu(const TArray<FChoice>& Choices,FString& Current,TFunction<void(FString)> Select)
	{
		TSharedPtr<TArray<FItem>> Options = MakeShared<TArray<FItem>>();
		FItem Initial;
		for (const auto& Choice : Choices)
		{
			FItem Entry = MakeShared<FChoice>(Choice);
			Options->Add(Entry);
			if (Choice.Id == Current) Initial = Entry;
		}
		return SNew(SComboBox<FItem>).ComboBoxStyle(TSAVDialog::ComboBoxStyle()).ItemStyle(TSAVDialog::ItemStyle()).ContentPadding(FMargin(8,6)).OptionsSource(Options.Get()).InitiallySelectedItem(Initial).MaxListHeight(305)
			.ContentPadding(FMargin(10,6))
			.OnGenerateWidget_Lambda([](FItem Item)
			{
				return SNew(SBox).Padding(FMargin(6,4))[SNew(STextBlock).Text(Item->Description())];
			})
			.OnSelectionChanged_Lambda([Select](FItem Item,ESelectInfo::Type){ if (Item) Select(Item->Id); })
			[SNew(STextBlock).Text_Lambda([Options,&Current]
			{
				for (auto& Entry : *Options) if (Entry->Id == Current) return Entry->Description();
				return FText::FromString(Current);
			})];
	}
}

TSharedRef<SWidget> FTSAVF34Panel::TrussColor(bool& bBlack, TFunction<void()> Changed)
{
	using namespace TSAVF34UI;
	return SNew(SHorizontalBox)
		+SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0,0,12,0)
			[SNew(STextBlock).Text(FText::FromString(TEXT("Truss color"))).ColorAndOpacity(FLinearColor::White)
				.Font(FCoreStyle::GetDefaultFontStyle("Bold",11))]
		+SHorizontalBox::Slot().FillWidth(1)[Pair(
			Button(TEXT("Silver"),[&bBlack,Changed]{bBlack=false;Changed();},[&bBlack]{return !bBlack;}),
			Button(TEXT("Black"),[&bBlack,Changed]{bBlack=true;Changed();},[&bBlack]{return bBlack;}))];
}

TSharedRef<SWidget> FTSAVF34Panel::Build(FTSAVF34Settings& S, TFunction<void()> Changed, TFunction<float()> AutoWidthCm, bool* AutoDrapeSpacing, bool bLEDHeader)
{
	using namespace TSAVF34UI;
	const bool bDrapeHeader=AutoDrapeSpacing!=nullptr;
	if (!Changed) Changed = []{};
	if (!AutoWidthCm) AutoWidthCm = []{return 0.f;};
	auto Fields = SNew(SVerticalBox);
	auto Add = [&](TSharedRef<SWidget> Field)
	{
		Fields->AddSlot().AutoHeight().Padding(0,4)[Field];
	};
	auto Auto = [&S]{ return S.SKU == TEXT("AUTO"); };
	auto Part = [&S]{ return FTSAVF34Catalog::Find(S.SKU); };
	auto Ring = [Part]{ return Part() && Part()->ArcDeg && !Part()->bCorner; };

	TArray<FChoice> Models, Motors;
	Models.Add(FChoice{TEXT("AUTO"),TEXT("Auto fit   /   straight sections")});
	// Present the useful full-size lengths first, short spacers at the end.
	for (int32 Group : {0,1,2})
		for (auto& P : FTSAVF34Catalog::Parts())
			if ((!bLEDHeader || (!P.ArcDeg && !P.bCorner)) && (P.ArcDeg ? 1 : P.LengthCm < 30 ? 2 : 0)==Group)
				Models.Add(FChoice{P.SKU,FString(),&P});
	for (auto& M : FTSAVF34Catalog::Motors())
	{
		if ((bDrapeHeader || bLEDHeader) && FString(M.Model)==TEXT("None")) continue;
		Motors.Add(FChoice{M.Model,FString(M.Model)==TEXT("None") ? FString(TEXT("No motors")) : FString(M.Model),nullptr,M.WLLKg});
	}

	Add(SNew(STextBlock).ColorAndOpacity(Mint).Font(FCoreStyle::GetDefaultFontStyle("Bold",13))
		.Text_Lambda([]{
			return FText::FromString(FString::Printf(TEXT("Global Truss F34    /    %s %s square"),
				*TSAVUnits::Number(TSAVUnits::Short(29),2),TSAVUnits::DetailUnit()));
		}));
	// Drape exposes its finish directly under the ground/flown switch.
	if (bLEDHeader) Add(TrussColor(S.bBlack,Changed));
	if (!bDrapeHeader) Add(Menu(Models,S.SKU,[&S,Changed](FString SKU)
	{
		S.SKU = SKU;
		S.Count = 1;
		Changed();
	}));
	if (!bDrapeHeader && !bLEDHeader) Add(Pair(
		Button(TEXT("Auto fit"),[&S,Changed]{ S.SKU=TEXT("AUTO"); S.Count=1; Changed(); },Auto),
		Button(TEXT("Full ring"),[&S,Ring,Part,Changed]
		{
			if (!Ring()) S.SKU=TEXT("SQ-C6 ARC45");
			S.Count=Part()->MaxCount();
			Changed();
		},[Ring,Part,&S]{ return Ring() && S.Count==Part()->MaxCount(); })));

	auto Amount = SNew(SVerticalBox);
	Amount->AddSlot().AutoHeight()[SNew(SBox)
		.Visibility_Lambda([Auto,AutoWidthCm]{return Auto() && AutoWidthCm()<=0 ? EVisibility::Visible : EVisibility::Collapsed;})
		[Measure(TEXT("Minimum span"),TSAVMeasure::EKind::Meters,S.TargetM,.25f,500.f,Changed)]];
	Amount->AddSlot().AutoHeight()[SNew(STextBlock)
		.Visibility_Lambda([Auto,AutoWidthCm]{return Auto() && AutoWidthCm()>0 ? EVisibility::Visible : EVisibility::Collapsed;})
		.ColorAndOpacity(Dim).AutoWrapText(true).Text_Lambda([AutoWidthCm,bDrapeHeader,bLEDHeader]
		{
			return FText::FromString((bLEDHeader?TEXT("Wall fit   "):bDrapeHeader?TEXT("Drape fit   "):TEXT("Stage fit   "))+TSAVUnits::Length(AutoWidthCm())+TEXT(" min"));
		})];
	Amount->AddSlot().AutoHeight()[SNew(SBox).Visibility_Lambda([Auto]{return Auto() ? EVisibility::Collapsed : EVisibility::Visible;})
		[SNew(SVerticalBox)
		+SVerticalBox::Slot().AutoHeight().Padding(0,0,0,3)[SNew(STextBlock).ColorAndOpacity(Dim)
			.Text_Lambda([Part]{return FText::FromString(FString::Printf(TEXT("Sections (max %d)"),Part() ? Part()->MaxCount() : 1));})]
		+SVerticalBox::Slot().AutoHeight()[SNew(SNumericEntryBox<int32>).EditableTextBoxStyle(TSAVDialog::NumericStyle()).TypeInterface(MakeShared<TSAVCalc::TInterface<int32>>()).MinValue(1).MaxValue(128)
			.Value_Lambda([&S]{return S.Count;})
			.OnValueCommitted_Lambda([Part,&S,Changed](int32 N,ETextCommit::Type)
			{
				S.Count=FMath::Clamp(N,1,Part() ? Part()->MaxCount() : 1);
				Changed();
			})]]];
	if (bDrapeHeader || bLEDHeader) Add(Amount);
	else Add(Pair(Amount,TrussColor(S.bBlack,Changed)));
	Add(Label(TEXT("Chain hoists"),12,Mint));
	Add(Menu(Motors,S.Motor,[&S,Changed](FString Motor)
	{
		for (const auto& M : FTSAVF34Catalog::Motors())
			if (Motor == M.Model)
			{
				S.Motor=Motor;
				S.WLLKg=M.WLLKg;
				S.BodyKg=M.BodyKg;
				S.ChainKgPerM=M.ChainKgPerM;
				break;
			}
		Changed();
	}));
	auto Details = SNew(SVerticalBox).Visibility_Lambda([&S]
	{
		return S.Motor==TEXT("None") ? EVisibility::Collapsed : EVisibility::Visible;
	});
	if (bDrapeHeader)
	{
		Details->AddSlot().AutoHeight().Padding(0,3)[Pair(
			Button(TEXT("Auto spacing"),[AutoDrapeSpacing,Changed]{*AutoDrapeSpacing=true;Changed();},[AutoDrapeSpacing]{return *AutoDrapeSpacing;}),
			Button(TEXT("Manual spacing"),[AutoDrapeSpacing,Changed]{*AutoDrapeSpacing=false;Changed();},[AutoDrapeSpacing]{return !*AutoDrapeSpacing;}))];
		Details->AddSlot().AutoHeight().Padding(0,3)[SNew(STextBlock).AutoWrapText(true).ColorAndOpacity(Dim)
			.Text_Lambda([]{return FText::FromString(FString::Printf(TEXT("Auto places motors within %s of both truss ends and no more than %s apart."),
				*TSAVUnits::Length(8.*30.48),*TSAVUnits::Length(40.*30.48)));})];
	}
	auto ManualSpacing=[AutoDrapeSpacing]{return !AutoDrapeSpacing || !*AutoDrapeSpacing;};
	Details->AddSlot().AutoHeight().Padding(0,3)[Pair(
		SNew(SBox).IsEnabled_Lambda(ManualSpacing)[Number(TEXT("Motor count"),S.Picks,1,FTSAVF34Settings::MaxPicks,Changed)],
		Measure(TEXT("Chain per motor"),TSAVMeasure::EKind::Meters,S.ChainM,0.f,500.f,Changed))];
	Details->AddSlot().AutoHeight().Padding(0,3)[Pair(
		Measure(TEXT("Motor body"),TSAVMeasure::EKind::Kilograms,S.BodyKg,0.f,5000.f,Changed),Measure(TEXT("Chain"),TSAVMeasure::EKind::KgPerMeter,S.ChainKgPerM,0.f,100.f,Changed))];
	Details->AddSlot().AutoHeight().Padding(0,3)[Pair(
		Measure(TEXT("Motor WLL"),TSAVMeasure::EKind::Kilograms,S.WLLKg,0.f,100000.f,Changed),
		SNew(SBox).IsEnabled_Lambda(ManualSpacing).Visibility_Lambda([&S,Ring,Part]
		{
			return S.Picks>1 && !(Ring() && S.Count==Part()->MaxCount()) ? EVisibility::Visible : EVisibility::Hidden;
		})[Number(TEXT("Inset each end (%)"),S.EndInsetPercent,0.f,45.f,Changed)])];
	Details->AddSlot().AutoHeight().Padding(0,4)[Label(TEXT("Points are evenly spaced. GIS presets use LP D8+ single fall, 3-phase, 8:1 reference values. Check the nameplate and enter the actual motor and chain data."))];
	Add(Details);
	Add(Measure(TEXT("Additional hardware, bags and slings per assembly"),TSAVMeasure::EKind::Kilograms,S.ExtraKg,0.f,100000.f,Changed));
	auto Map=SNew(SMotorMap);
	Map->Data=&S;
	Map->Width=AutoWidthCm;
	Add(SNew(SBorder).BorderImage(FCoreStyle::Get().GetBrush("WhiteBrush")).BorderBackgroundColor(Ink).Padding(12)
		[SNew(SHorizontalBox)
			+SHorizontalBox::Slot().FillWidth(1).VAlign(VAlign_Center)
				[SNew(STextBlock).ColorAndOpacity(Mint).AutoWrapText(true).Font(FCoreStyle::GetDefaultFontStyle("Regular",11))
					.Text_Lambda([&S,AutoWidthCm]{return FText::FromString(FTSAVF34Catalog::Summary(S,AutoWidthCm()));})]
			+SHorizontalBox::Slot().AutoWidth().Padding(8,0,0,0)
				[SNew(SVerticalBox).Visibility_Lambda([&S]{return S.Motor==TEXT("None") ? EVisibility::Collapsed : EVisibility::Visible;})
					+SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Center)[Label(TEXT("Motor positions"))]
					+SVerticalBox::Slot().AutoHeight()[Map]]]);
	Add(Label(bLEDHeader ? TEXT("Header weight excludes cabinets, hanging bars and cables. Have a qualified rigger verify the complete load and suspension.")
		: bDrapeHeader ? TEXT("Header weight excludes fabric, bars and ties. Enter their weights in Show planner inventory. Have a qualified rigger verify the suspension.")
		: TEXT("Assign equipment and cables in Show Planner. These estimates exclude attached gear, dynamic forces and structural checks. Have a qualified rigger approve the system.")));
	return Fields;
}

TSharedRef<SWidget> UTSAVF34Widget::RebuildWidget()
{
	using namespace TSAVF34UI;
	if (Editing.IsValid())
	{
		Draft=Editing->GetSettings();
		Placement=Editing->GetActorLocation();
		Yaw=Editing->GetActorRotation().Yaw;
	}
	X=Placement.X*.01;
	Y=Placement.Y*.01;
	Z=Editing.IsValid() || Placement.Z>100 ? Placement.Z*.01 : 5.;
	auto Changed=[this]{Error.Reset();};
	auto Controls=SNew(SHorizontalBox);
	Controls->AddSlot().AutoWidth()[Button(TEXT("Cancel"),[this]{RemoveFromParent();})];
	Controls->AddSlot().FillWidth(1)[SNew(SSpacer)];
	if (Editing.IsValid()) Controls->AddSlot().AutoWidth().Padding(0,0,8,0)[Button(TEXT("Place as new"),[this]{Apply(true);})];
	Controls->AddSlot().AutoWidth()[Button(Editing.IsValid() ? TEXT("Apply changes") : TEXT("Place truss"),
		[this]{Apply(false);},[]{return true;})];

	return SNew(SBorder).BorderImage(FCoreStyle::Get().GetBrush("WhiteBrush")).BorderBackgroundColor(FLinearColor(.004,.009,.018,.86))
		.HAlign(HAlign_Center).VAlign(VAlign_Center).Padding(14)
		[SNew(SBox).WidthOverride(675).HeightOverride(770)
			[SNew(SBorder).BorderImage(FCoreStyle::Get().GetBrush("WhiteBrush")).BorderBackgroundColor(Card).Padding(18)
				[SNew(SVerticalBox)
				+SVerticalBox::Slot().AutoHeight().Padding(0,0,0,8)[Label(Editing.IsValid() ? TEXT("Edit truss and motors") : TEXT("Place truss and motors"),19,FLinearColor::White)]
				+SVerticalBox::Slot().FillHeight(1)
				[SNew(SScrollBox)
					+SScrollBox::Slot().Padding(0,0,8,0)[FTSAVF34Panel::Build(Draft,Changed,[]{return 0.f;})]
					+SScrollBox::Slot().Padding(0,10,8,4)[Label(TEXT("Assembly center"),12,Mint)]
					+SScrollBox::Slot().Padding(0,4,8,4)[Pair(
						Pair(Measure(TEXT("Upstage X"),TSAVMeasure::EKind::Meters,X,-10000.,10000.,Changed),Measure(TEXT("Right Y"),TSAVMeasure::EKind::Meters,Y,-10000.,10000.,Changed)),
						Pair(Measure(TEXT("Height Z"),TSAVMeasure::EKind::Meters,Z,-10000.,10000.,Changed),Number(TEXT("Turn (deg)"),Yaw,-360.,360.,Changed)))]
					+SScrollBox::Slot().Padding(0,4,8,4)[Label(TEXT("Check clearances and fixture positions after placing. Lights are separate scene objects."))]]
				+SVerticalBox::Slot().AutoHeight().Padding(0,4)
					[SNew(STextBlock).ColorAndOpacity(FLinearColor(1,.57f,.23f)).AutoWrapText(true)
						.Text_Lambda([this]{return FText::FromString(Error);})]
				+SVerticalBox::Slot().AutoHeight().Padding(0,6,0,0)[Controls]]]];
}

void UTSAVF34Widget::Apply(bool bNew)
{
	if (!GetGameInstance() || !GetWorld() || !ATSAVF34Rig::Validate(Draft,0,Error)) return;
	if (!bNew && Editing.IsStale()) { Error=TEXT("This truss has been removed."); return; }
	auto* Rig=bNew ? nullptr : Editing.Get();
	auto* Commands=GetGameInstance()->GetSubsystem<UTSAVCommandSubsystem>();
	const FVector P=FVector(X,Y,Z)*100.;
	if (!Commands || P.ContainsNaN() || !FMath::IsFinite(Yaw))
	{
		Error=TEXT("Check placement coordinates.");
		return;
	}
	const bool bCreate=!Rig;
	FRotator Rotation(0,Yaw,0);
	if (Rig)
	{
		auto* Identity=Rig->FindComponentByClass<UTSAVSceneObjectComponent>();
		if (!Identity || Identity->bLocked) { Error=TEXT("Unlock this truss before editing."); return; }
		if (!Rig->GetActorScale3D().Equals(FVector::OneVector,.001))
		{
			Error=TEXT("Reset the scale to 1 or place as new to preserve catalog dimensions.");
			return;
		}
		Rotation=Rig->GetActorRotation();
		Rotation.Yaw=Yaw;
	}
	else Rig=GetWorld()->SpawnActor<ATSAVF34Rig>(P,Rotation);
	if (!Rig) { Error=TEXT("Could not place this truss."); return; }
	const FString Before=Rig->CaptureTSAVState();
	if (!Rig->Configure(Draft))
	{
		if (bCreate) Rig->Destroy();
		Error=TEXT("Could not draw this truss. Check the F34 catalog selection.");
		return;
	}
	if (bCreate)
	{
		auto* Identity=UTSAVSceneObjectComponent::EnsureForActor(Rig);
		Identity->DisplayName=FText::FromString(TEXT("Global Truss F34"));
		if (!Commands->CommitSpawnedActor(Rig,FText::FromString(TEXT("Place F34 truss"))))
		{
			Rig->Destroy();
			Error=TEXT("The truss or its motors exceed the selected room bounds.");
			return;
		}
	}
	else
	{
		Commands->CommitAppliedActorState(Rig,Before,FText::FromString(TEXT("Edit F34 truss")),&Error);
		if (!Error.IsEmpty()) return;
		const FTransform Pose(Rotation,P);
		if (!Rig->GetActorTransform().Equals(Pose,.001))
			Commands->SetActorTransform(Rig,Pose,FText::FromString(TEXT("Position F34 truss")));
	}
	if (auto* Local=GetOwningLocalPlayer()) Local->GetSubsystem<UTSAVSelectionSubsystem>()->SelectActor(Rig);
	RemoveFromParent();
}

