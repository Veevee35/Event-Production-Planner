// Copyright TSAV. All Rights Reserved.
#include "UI/TSAVLightPanel.h"
#include "UI/TSAVCalculation.h"
#include "Lighting/TSAVFixtureSharing.h"
#include "Library/DMXEntityFixturePatch.h"
#include "Library/DMXEntityFixtureType.h"
#include "Widgets/Input/SNumericEntryBox.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Text/STextBlock.h"
#include "Widgets/SBoxPanel.h"
#include "Styling/CoreStyle.h"
#include "Misc/Paths.h"

namespace TSAVWheelUI
{
	struct FEditor
	{
		int32 First=32,Last=47,Index=0;
		FString Status;
		bool bExpand=false;
	};
	static TSharedRef<STextBlock> Caption(const FString& Label)
	{
		return SNew(STextBlock).Text(FText::FromString(Label)).Font(FCoreStyle::GetDefaultFontStyle("Regular",10))
			.ColorAndOpacity(FLinearColor(.61f,.73f,.85f)).AutoWrapText(true);
	}
	static TSharedRef<SWidget> Field(int32 Max,TFunction<TOptional<int32>()> Read,TFunction<void(int32)> Write)
	{
		return SNew(SNumericEntryBox<int32>).TypeInterface(MakeShared<TSAVCalc::TInterface<int32>>()).AllowSpin(false).MinValue(0).MaxValue(Max)
			.Font(FCoreStyle::GetDefaultFontStyle("Bold",10)).Value_Lambda([Read]{return Read();})
			.OnValueCommitted_Lambda([Write,Max](int32 Value,ETextCommit::Type Commit)
			{
				if (Commit!=ETextCommit::OnCleared) Write(FMath::Clamp(Value,0,Max));
			});
	}
	static bool HasWheel(const ATSAVDMXFixture& Light)
	{
		auto* Patch=Light.GetFixturePatch();
		const auto* Mode=Patch?Patch->GetActiveMode():nullptr;
		return Mode && Mode->Functions.ContainsByPredicate([](const auto& Fn){
			return ATSAVDMXFixture::CanonicalizeAttribute(Fn.Attribute.Name)==TEXT("gobo");
		});
	}
}

TSharedRef<SWidget> UTSAVLightPanel::FixtureCustomizations()
{
	using namespace TSAVWheelUI;
	const auto State=MakeShared<FEditor>();
	auto Lights=[this]()
	{
		TArray<ATSAVDMXFixture*> Targets;
		for (const auto& Member:Members)
			if (auto* Head=Cast<ATSAVDMXFixture>(Member.Get()); Head && CanControl(Head)) Targets.Add(Head);
		return Targets;
	};
	auto Pick=[this,State]() -> const FTSAVCustomGobo*
	{
		auto* Head=Fixture.Get();
		if (!Head || Head->CustomGobos.IsEmpty()) return nullptr;
		return &Head->CustomGobos[FMath::Clamp(State->Index,0,Head->CustomGobos.Num()-1)];
	};
	auto ChooseSlot=[this,State,Pick](int32 Step)
	{
		if (!Pick()) return;
		const int32 Count=Fixture->CustomGobos.Num();
		State->Index=(FMath::Clamp(State->Index,0,Count-1)+Count+Step)%Count;
		State->First=Pick()->First;
		State->Last=Pick()->Last;
		State->Status.Reset();
	};
	auto UseSlot=[this,State,Lights,Pick](bool bRemove)
	{
		if (!Pick()) return;
		const int32 A=Pick()->First,B=Pick()->Last;
		Edit(bRemove?TEXT("Remove SVG gobo"):TEXT("Select SVG gobo"),[&]{
			int32 Count=0;
			for(auto* Head:Lights())
			{
				const int32 Index=Head->CustomGobos.IndexOfByPredicate([&](const auto& Slot){return Slot.First==A && Slot.Last==B;});
				if (Index==INDEX_NONE) continue;
				if (bRemove) { Head->CustomGobos.RemoveAt(Index); Head->RefreshPreview(); }
				else
				{
					FDMXNormalizedAttributeValueMap Values;
					Values.Map.Add(FDMXAttributeName(TEXT("Gobo")),((A+B)/2)/255.f);
					Head->ApplyAttributeValues(Values,true);
				}
				++Count;
			}
			State->Status=FString::Printf(TEXT("%s DMX %d-%d on %d light(s)."),bRemove?TEXT("Removed"):TEXT("Selected"),A,B,Count);
		});
	};
	auto Add=[this,State,Lights]()
	{
		State->Status.Reset();
		if (State->Last<State->First) {State->Status=TEXT("End must be at or above Start.");return;}
		FString Path;
		if (!FTSAVFixturePreset::Choose(Path,true,false,State->Status)) return;
		FTSAVCustomGobo Slot;
		Slot.Name=FPaths::GetBaseFilename(Path).Left(100);
		Slot.First=State->First; Slot.Last=State->Last;
		if (!FTSAVFixturePreset::ReadSVG(Path,Slot.SVG,State->Status)) return;
		RefreshGroup();
		const auto Targets=Lights();
		if (Targets.IsEmpty()) return;
		// Preflight the entire selection. A collision on one head must not leave
		// the others half programmed or create an undo entry.
		for (auto* Head:Targets)
		{
			auto Copy=Head->CustomGobos;
			if (!FTSAVCustomGobo::Replace(Copy,Slot,State->Status)) return;
		}
		int32 PreviewOnly=0;
		Edit(TEXT("Import SVG gobo"),[&]{
			for(auto* Head:Targets)
			{
				FTSAVCustomGobo::Replace(Head->CustomGobos,Slot,State->Status);
				if (!HasWheel(*Head)) ++PreviewOnly;
				FDMXNormalizedAttributeValueMap Values;
				Values.Map.Add(FDMXAttributeName(TEXT("Gobo")),((Slot.First+Slot.Last)/2)/255.f);
				Head->ApplyAttributeValues(Values,true);
			}
		});
		State->Index=Targets[0]->CustomGobos.IndexOfByPredicate([&](const auto& Item){return Item.First==Slot.First;});
		State->Status=FString::Printf(TEXT("%s on %d light(s)."),*Slot.Name,Targets.Num());
		if (PreviewOnly) State->Status+=FString::Printf(TEXT(" %d have no patched gobo channel."),PreviewOnly);
	};
	auto Export=[this,State,Lights]()
	{
		RefreshGroup();
		const auto Targets=Lights();
		FString Path;
		if (!FTSAVFixturePreset::Choose(Path,false,true,State->Status)) return;
		if (FTSAVFixturePreset::Save(Path,Targets,State->Status))
		{
			ExportPath=Path;
			State->Status=FString::Printf(TEXT("Saved %d fixture(s) to %s. Import from Choose a light."),Targets.Num(),*FPaths::GetCleanFilename(Path));
		}
	};
	auto Box=SNew(SVerticalBox);
	Box->AddSlot().AutoHeight()[Slider(TEXT("Wheel"),TEXT("Gobo"))];
	Box->AddSlot().AutoHeight().Padding(1,2,1,4)
	[SNew(STextBlock).Font(FCoreStyle::GetDefaultFontStyle("Bold",10)).AutoWrapText(true)
		.ColorAndOpacity(FLinearColor(.23f,.86f,.76f)).Text_Lambda([this]
		{
			if (!Fixture.IsValid()) return FText::GetEmpty();
			if (Mixed(TEXT("Gobo"))) return FText::FromString(TEXT("Mixed wheel positions"));
			const float V=Read(TEXT("Gobo"));
			const auto* Active=Fixture->FindCustomGobo(V);
			return FText::FromString(Active ? FString::Printf(TEXT("DMX %d    %s"),FMath::RoundToInt(V*255),*Active->Name)
				: FString::Printf(TEXT("Wheel %d / 255    Stock pattern"),FMath::RoundToInt(V*255)));
		})];
	Box->AddSlot().AutoHeight().Padding(0,1)
	[Button(TEXT(""),[State]{State->bExpand=!State->bExpand;},[State]{return State->bExpand;},
		[State]{return FText::FromString(State->bExpand?TEXT("Hide SVG and color tuning"):TEXT("SVG gobos and color tuning"));})];
	auto Tools=SNew(SVerticalBox).Visibility_Lambda([State]{return State->bExpand?EVisibility::Visible:EVisibility::Collapsed;});
	Tools->AddSlot().AutoHeight().Padding(1,5)[Caption(TEXT("Primary wheel  /  DMX 0–255. Use the exact range to replace a slot. Check the fixture chart before output."))];
	Tools->AddSlot().AutoHeight()
	[SNew(SHorizontalBox)
		+SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(2,0,5,0)[Caption(TEXT("Start"))]
		+SHorizontalBox::Slot().FillWidth(1)[Field(255,[State]{return TOptional<int32>(State->First);},[State](int32 N){State->First=N;})]
		+SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(9,0,5,0)[Caption(TEXT("End"))]
		+SHorizontalBox::Slot().FillWidth(1)[Field(255,[State]{return TOptional<int32>(State->Last);},[State](int32 N){State->Last=N;})]];
	Tools->AddSlot().AutoHeight().Padding(0,4)[Button(TEXT("Import SVG gobo"),Add)];
	auto Saved=SNew(SVerticalBox).Visibility_Lambda([Pick]{return Pick()?EVisibility::Visible:EVisibility::Collapsed;});
	Saved->AddSlot().AutoHeight()[SNew(SHorizontalBox)
		+SHorizontalBox::Slot().AutoWidth()[SNew(SBox).WidthOverride(32)[Button(TEXT("<"),[ChooseSlot]{ChooseSlot(-1);})]]
		+SHorizontalBox::Slot().FillWidth(1).VAlign(VAlign_Center).Padding(6,1)
		[SNew(STextBlock).AutoWrapText(true).Justification(ETextJustify::Center).Font(FCoreStyle::GetDefaultFontStyle("Bold",10))
			.Text_Lambda([Pick]{const auto* S=Pick();return S?FText::FromString(FString::Printf(TEXT("%s   %d–%d"),*S->Name,S->First,S->Last)):FText::GetEmpty();})]
		+SHorizontalBox::Slot().AutoWidth()[SNew(SBox).WidthOverride(32)[Button(TEXT(">"),[ChooseSlot]{ChooseSlot(1);})]]];
	Saved->AddSlot().AutoHeight().Padding(0,4)
	[SNew(SHorizontalBox)
		+SHorizontalBox::Slot().FillWidth(1).Padding(0,0,2,0)[Button(TEXT("Use slot"),[UseSlot,ChooseSlot]{ChooseSlot(0);UseSlot(false);})]
		+SHorizontalBox::Slot().FillWidth(1).Padding(2,0,0,0)[Button(TEXT("Remove slot"),[UseSlot]{UseSlot(true);})]];
	Tools->AddSlot().AutoHeight()[Saved];
	Tools->AddSlot().AutoHeight().Padding(1,5)[Caption(TEXT("Preview RGB gain  /  %"))];
	auto RGB=SNew(SHorizontalBox);
	for(int32 I=0;I<3;++I)
	{
		RGB->AddSlot().AutoWidth().Padding(3,0).VAlign(VAlign_Center)[Caption(I==0?TEXT("R"):I==1?TEXT("G"):TEXT("B"))];
		RGB->AddSlot().FillWidth(1)[Field(100,[this,I]()->TOptional<int32>{
			TOptional<int32> Common;
			for (const auto& Member:Members) if (const auto* Head=Cast<ATSAVDMXFixture>(Member.Get()))
			{
				const auto& C=Head->CalibrationGain;
				const int32 N=FMath::RoundToInt(100*(I==0?C.R:I==1?C.G:C.B));
				if (Common.IsSet() && Common.GetValue()!=N) return {};
				Common=N;
			}
			return Common;
		},[this,Lights,I](int32 N){
			Edit(TEXT("Tune fixture color"),[&]{
				for (auto* Head:Lights())
				{
					auto& C=Head->CalibrationGain;
					(I==0?C.R:I==1?C.G:C.B)=N*.01f;
					Head->RefreshPreview();
				}
			});
		})];
	}
	Tools->AddSlot().AutoHeight().Padding(0,0,0,5)[RGB];
	Box->AddSlot().AutoHeight()[Tools];
	Box->AddSlot().AutoHeight().Padding(0,2)[Button(TEXT("Export custom fixtures"),Export)];
	Box->AddSlot().AutoHeight().Padding(1,2)[SNew(STextBlock).AutoWrapText(true).Font(FCoreStyle::GetDefaultFontStyle("Regular",10))
		.ColorAndOpacity(FLinearColor(1.f,.8f,.43f)).Text_Lambda([State]{return FText::FromString(State->Status);})];
	return Box;
}
