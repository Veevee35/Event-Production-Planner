// Copyright TSAV. All Rights Reserved.
#include "TSAVBindingRows.h"

#include "Interaction/TSAVBlockingBindings.h"
#include "Interaction/TSAVViewerPreferences.h"
#include "Styling/CoreStyle.h"
#include "TSAVDialogStyle.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SComboButton.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SUniformGridPanel.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Text/STextBlock.h"

namespace TSAVBindingRows
{
	using K=ETSAVBlockingKey;
	using Bindings=FTSAVBlockingBindings;

	struct FRow
	{
		K Action;
		const TCHAR* Name;
	};

	static constexpr FRow Rows[]={
		{K::Camera,TEXT("Follow / Free cam")}, {K::Character,TEXT("Camera / performer")},
		{K::Forward,TEXT("Move forward")}, {K::Back,TEXT("Move back")},
		{K::Left,TEXT("Move left")}, {K::Right,TEXT("Move right")},
		{K::Lower,TEXT("Lower camera")}, {K::Raise,TEXT("Raise camera")},
		{K::Fast,TEXT("Move faster")}, {K::Record,TEXT("Record / keep take")},
		{K::Discard,TEXT("Discard take")}, {K::Rewind,TEXT("Rewind to start")},
		{K::Exit,TEXT("Return to timeline")}
	};
	static_assert(UE_ARRAY_COUNT(Rows)==int32(K::Count));

	static TSharedRef<STextBlock> Caption(const TCHAR* Text,bool bMuted=false)
	{
		return SNew(STextBlock).Text(FText::FromString(Text)).AutoWrapText(true)
			.Font(FCoreStyle::GetDefaultFontStyle(bMuted?"Regular":"Bold",bMuted?11:12))
			.ColorAndOpacity(bMuted?TSAVDialog::Muted:TSAVDialog::Label);
	}

	static TSharedRef<SWidget> Picker(const TArray<FKey>& Choices,bool bPad,
		TFunction<FString()> Display,TFunction<FKey()> Current,
		TFunction<const TCHAR*(const FKey&)> Conflict,TFunction<void(const FKey&)> Pick)
	{
		const FLinearColor Teal(.013f,.16f,.19f);
		auto Combo=SNew(SComboButton).ComboButtonStyle(TSAVDialog::ComboStyle()).Method(EPopupMethod::UseCurrentWindow)
			.MenuPlacement(MenuPlacement_ComboBoxRight)
			.ButtonStyle(TSAVDialog::ButtonStyle()).ContentPadding(FMargin(10,6))
			.ForegroundColor(TSAVDialog::Label).ButtonColorAndOpacity(Teal)
			.ButtonContent()[SNew(STextBlock).Font(FCoreStyle::GetDefaultFontStyle("Bold",12))
				.ColorAndOpacity(TSAVDialog::Label)
				.Text_Lambda([Display]{return FText::FromString(Display());})];
		const TWeakPtr<SComboButton> Anchor=Combo;
		Combo->SetOnGetMenuContent(FOnGetContent::CreateLambda([&Choices,Current,Conflict,Pick,bPad,Anchor,Teal]() -> TSharedRef<SWidget>
		{
			const int32 Columns=bPad?3:6;
			auto Grid=SNew(SUniformGridPanel).SlotPadding(FMargin(2)).MinDesiredSlotHeight(32.f);
			for (int32 Index=0;Index<Choices.Num();++Index)
			{
				const FKey Input=Choices[Index];
				const FString Label=Bindings::Label(Input);
				const bool bCurrent=Input==Current();
				const TCHAR* Other=bCurrent?nullptr:Conflict(Input);
				const FString Description=Other?FString::Printf(TEXT("Swap with %s"),Other):Label;
				Grid->AddSlot(Index%Columns,Index/Columns)
				[SNew(SButton).ButtonStyle(TSAVDialog::ButtonStyle()).ContentPadding(FMargin(4,5))
					.HAlign(HAlign_Center).VAlign(VAlign_Center)
					.ButtonColorAndOpacity(bCurrent?Teal:TSAVDialog::Surface)
					.ToolTipText(FText::FromString(Description))
					.OnClicked_Lambda([Anchor,Pick,Input]{
						if (auto Open=Anchor.Pin())
						{
							Pick(Input);
							Open->SetIsOpen(false);
						}
						return FReply::Handled();
					})
					[SNew(STextBlock).ColorAndOpacity(TSAVDialog::Label)
						.Font(FCoreStyle::GetDefaultFontStyle("Bold",11)).Text(FText::FromString(Label))]];
			}
			return SNew(SBorder).Padding(6).BorderImage(FCoreStyle::Get().GetBrush("WhiteBrush"))
				.BorderBackgroundColor(TSAVDialog::Chrome)[Grid];
		}));
		return Combo;
	}

	static TSharedRef<SWidget> Field(Bindings& Draft,K Action,bool bPad)
	{
		const auto Assigned=[&Draft,bPad](K Which){return bPad?Draft.Pad(Which):Draft.Key(Which);};
		if (!Bindings::Editable(Action,bPad))
		{
			const FKey Input=Assigned(Action);
			return SNew(SBox).Padding(FMargin(11,5)).VAlign(VAlign_Center)
				[Caption(Input.IsValid()?*Bindings::Label(Input):TEXT("Left stick"),true)];
		}
		return Picker(Bindings::Options(bPad),bPad,
			[Assigned,Action]{return Bindings::Label(Assigned(Action));},
			[Assigned,Action]{return Assigned(Action);},
			[Assigned](const FKey& Input)->const TCHAR*{
				for (const auto& Row : Rows)
					if (Assigned(Row.Action)==Input) return Row.Name;
				return nullptr;
			},
			[&Draft,Action,bPad](const FKey& Input){Draft.Assign(Action,bPad,Input);});
	}

	TSharedRef<SWidget> BuildViewer(FTSAVViewerPreferences& Draft)
	{
		using V=ETSAVViewerKey;
		auto List=SNew(SVerticalBox);
		List->AddSlot().AutoHeight()[Caption(TEXT("Using an assigned key swaps the actions within its group."),true)];
		const auto Group=[List,&Draft](const TCHAR* Title,V Start,V End)
		{
			List->AddSlot().AutoHeight().Padding(0,16,0,5)
				[SNew(STextBlock).Text(FText::FromString(Title)).ColorAndOpacity(FLinearColor(.32f,.88f,.79f))
					.Font(FCoreStyle::GetDefaultFontStyle("Bold",12))];
			for (int32 I=int32(Start);I<int32(End);++I)
			{
				const V Id=V(I);
				auto Choice=Picker(FTSAVViewerPreferences::Options(),false,
					[&Draft,Id]{return Id>=V::Duplicate?TEXT("Ctrl + ")+Draft.Label(Id):Draft.Label(Id);},
					[&Draft,Id]{return Draft.Key(Id);},
					[&Draft,Start,End](const FKey& Input)->const TCHAR*{
						for (int32 N=int32(Start);N<int32(End);++N)
							if (Draft.Key(V(N))==Input) return FTSAVViewerPreferences::Title(V(N));
						return nullptr;
					},
					[&Draft,Id](const FKey& Input){Draft.Assign(Id,Input);});
				List->AddSlot().AutoHeight().Padding(0,3)
				[SNew(SHorizontalBox)
					+SHorizontalBox::Slot().FillWidth(2.f).VAlign(VAlign_Center).Padding(0,0,8,0)
						[Caption(FTSAVViewerPreferences::Title(Id))]
					+SHorizontalBox::Slot().FillWidth(1.f)[Choice]];
			}
		};
		Group(TEXT("Navigation  /  hold right mouse"),V::Forward,V::Frame);
		Group(TEXT("Editing"),V::Frame,V::Duplicate);
		Group(TEXT("Ctrl shortcuts"),V::Duplicate,V::Count);
		return List;
	}

	TSharedRef<SWidget> Build(FTSAVBlockingBindings& Draft)
	{
		auto List=SNew(SVerticalBox);
		List->AddSlot().AutoHeight().Padding(0,0,0,9)
			[Caption(TEXT("Choosing a key or button already in use swaps the two actions. L3 and R3 are stick clicks."),true)];
		const auto Add=[List](TSharedRef<SWidget> Name,TSharedRef<SWidget> Keyboard,TSharedRef<SWidget> Controller)
		{
			List->AddSlot().AutoHeight().Padding(0,3)
			[SNew(SHorizontalBox)
				+SHorizontalBox::Slot().FillWidth(1.5f).VAlign(VAlign_Center).Padding(0,0,8,0)[Name]
				+SHorizontalBox::Slot().FillWidth(1.f).VAlign(VAlign_Center).Padding(0,0,8,0)[Keyboard]
				+SHorizontalBox::Slot().FillWidth(1.f).VAlign(VAlign_Center)[Controller]];
		};
		Add(Caption(TEXT("Action"),true),Caption(TEXT("Keyboard"),true),Caption(TEXT("Controller"),true));
		for (const auto& Row : Rows)
			Add(Caption(Row.Name),Field(Draft,Row.Action,false),Field(Draft,Row.Action,true));
		return List;
	}
}
