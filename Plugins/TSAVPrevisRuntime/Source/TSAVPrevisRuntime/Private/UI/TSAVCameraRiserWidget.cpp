// Copyright TSAV. All Rights Reserved.
#include "UI/TSAVCameraRiserWidget.h"
#include "UI/TSAVCalculation.h"

#include "Core/TSAVUnits.h"
#include "Engine/LocalPlayer.h"
#include "Interaction/TSAVSceneObjectComponent.h"
#include "Interaction/TSAVSelectionSubsystem.h"
#include "Scene/TSAVCameraRiser.h"
#include "Scene/TSAVEventBuilder.h"
#include "TSAVDialogStyle.h"
#include "Styling/CoreStyle.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SCompoundWidget.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SCheckBox.h"
#include "Widgets/Input/SNumericEntryBox.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SScrollBox.h"
#include "Widgets/Text/STextBlock.h"

namespace TSAVRiserEditor
{
	using V=FTSAVEventVideo;
	static const FLinearColor Ink(.011f,.021f,.038f),Accent(.12f,.86f,.74f),Idle(.06f,.10f,.15f),Muted(.58f,.71f,.80f);

	static TSharedRef<STextBlock> Label(const FString& Caption,int32 Size=11,FLinearColor Color=FLinearColor::White)
	{
		return SNew(STextBlock).Font(FCoreStyle::GetDefaultFontStyle(Size>11?"Bold":"Regular",Size))
			.Text(FText::FromString(Caption)).ColorAndOpacity(Color);
	}

	class SEditor final : public SCompoundWidget
	{
	public:
		SLATE_BEGIN_ARGS(SEditor){} SLATE_ARGUMENT(UTSAVCameraRiserWidget*,Owner) SLATE_END_ARGS()
		void Construct(const FArguments& Args)
		{
			Owner=Args._Owner;
			const auto Rig=FTSAVCameraRiser::Find(Owner->Editing.Get());
			Riser=Rig.Riser;
			FString Name;
			if (Riser.IsValid())
			{
				Height=Riser->GetSettings().Height;
				bDeck=Rig.StairSide()!=INDEX_NONE;
				if (bDeck) Side=Rig.StairSide();
				if (const auto* Info=Riser->FindComponentByClass<UTSAVSceneObjectComponent>()) Name=Info->DisplayName.ToString();
			}
			else Error=TEXT("This deck has no matching riser. Select the camera riser to configure it.");
			auto Sides=SNew(SHorizontalBox);
			const TCHAR* Names[]={TEXT("Rear"),TEXT("Left"),TEXT("Right")};
			for (int32 I=0;I<3;++I)
				Sides->AddSlot().FillWidth(1).Padding(0,0,5,0)[SNew(SButton).ButtonStyle(TSAVDialog::ButtonStyle())
					.ContentPadding(FMargin(5,8)).HAlign(HAlign_Center)
					.ButtonColorAndOpacity_Lambda([this,I]{return Side==I ? Accent : Idle;})
					.OnClicked_Lambda([this,I]{Side=I;Error.Reset();return FReply::Handled();})
					[SNew(STextBlock).Text(FText::FromString(Names[I])).Font(FCoreStyle::GetDefaultFontStyle("Bold",11))
						.ColorAndOpacity_Lambda([this,I]{return FSlateColor(Side==I ? Ink : FLinearColor::White);})]];

			ChildSlot[SNew(SBorder).BorderImage(FCoreStyle::Get().GetBrush("WhiteBrush")).BorderBackgroundColor(Ink)
				.Padding(18).HAlign(HAlign_Center).VAlign(VAlign_Center)
				[SNew(SBox).WidthOverride(440).MaxDesiredHeight(460)
				[SNew(SScrollBox)+SScrollBox::Slot()[SNew(SVerticalBox)
					+SVerticalBox::Slot().AutoHeight()[Label(TEXT("Configure camera riser"),19)]
					+SVerticalBox::Slot().AutoHeight().Padding(0,5,0,18)[Label(Name,12,Accent)]
					+SVerticalBox::Slot().AutoHeight().Padding(0,0,0,18)[SNew(SHorizontalBox)
						+SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0,0,16,0)
						[Label(FString::Printf(TEXT("Riser height (%s)"),TSAVUnits::DetailUnit()),12)]
						+SHorizontalBox::Slot().FillWidth(1)[SNew(SNumericEntryBox<float>).EditableTextBoxStyle(TSAVDialog::NumericStyle()).TypeInterface(MakeShared<TSAVCalc::TInterface<float>>())
							.MinValue(float(TSAVUnits::Short(15.24))).MaxValue(float(TSAVUnits::Short(V::MaxRise)))
							.MaxFractionalDigits(2).Value_Lambda([this]{return float(TSAVUnits::Short(Height));})
							.OnValueCommitted_Lambda([this](float Value,ETextCommit::Type)
							{
								Height=FMath::Clamp(float(TSAVUnits::ShortCm(Value)),15.24f,V::MaxRise);
								Error.Reset();
							})]]
					+SVerticalBox::Slot().AutoHeight().Padding(0,0,0,16)
					[SNew(SCheckBox).IsChecked_Lambda([this]{return bDeck ? ECheckBoxState::Checked : ECheckBoxState::Unchecked;})
						.OnCheckStateChanged_Lambda([this](ECheckBoxState Value){bDeck=Value==ECheckBoxState::Checked;Error.Reset();})
						[Label(TEXT("Operator deck and stairs behind the camera"),12)]]
					+SVerticalBox::Slot().AutoHeight()[SNew(SVerticalBox).IsEnabled_Lambda([this]{return bDeck;})
						+SVerticalBox::Slot().AutoHeight().Padding(0,0,0,8)[Label(TEXT("Stair side looking toward the stage"),11,Muted)]
						+SVerticalBox::Slot().AutoHeight()[Sides]]
					+SVerticalBox::Slot().AutoHeight().Padding(0,14,0,18)
					[SNew(STextBlock).Font(FCoreStyle::GetDefaultFontStyle("Regular",11)).AutoWrapText(true)
						.ColorAndOpacity_Lambda([this]{return Error.IsEmpty()?Muted:FLinearColor(1,.5f,.25f);})
						.Text_Lambda([this]
						{
							if (!Error.IsEmpty()) return FText::FromString(Error);
							if (!bDeck) return FText::FromString(TEXT("The camera and its support move with the riser."));
							const auto Size=TSAVUnits::Length(V::RiserSide,TSAVUnits::Feet()?0:2);
							const int32 Steps=V::StairSteps(Height);
							return FText::FromString(FString::Printf(TEXT("%s × %s operator deck   /   %d treads   /   %s stair run"),
								*Size,*Size,Steps,*TSAVUnits::Length(V::Tread*Steps)));
						})]
					+SVerticalBox::Slot().AutoHeight()[SNew(SHorizontalBox)
						+SHorizontalBox::Slot().AutoWidth().Padding(0,0,10,0)
						[SNew(SButton).ButtonStyle(TSAVDialog::ButtonStyle()).ContentPadding(FMargin(14,8)).ButtonColorAndOpacity(Idle)
							.OnClicked_Lambda([this]{return Close();})[Label(TEXT("Cancel"))]]
						+SHorizontalBox::Slot().AutoWidth()
						[SNew(SButton).ButtonStyle(TSAVDialog::ButtonStyle()).ContentPadding(FMargin(14,8)).ButtonColorAndOpacity(Accent)
							.IsEnabled_Lambda([this]{return Riser.IsValid();})
							.OnClicked_Lambda([this]{return Apply();})[Label(TEXT("Apply changes"),11,Ink)]]]
				]]]];
		}
	private:
		FReply Close()
		{
			if (Owner.IsValid()) Owner->RemoveFromParent();
			return FReply::Handled();
		}
		FReply Apply()
		{
			if (!Owner.IsValid() || !Riser.IsValid()) return Close();
			auto Rig=FTSAVCameraRiser::Find(Riser.Get());
			if (!Rig.Apply(Height,bDeck ? Side : INDEX_NONE,Error)) return FReply::Handled();
			if (auto* Player=Owner->GetOwningLocalPlayer())
				if (auto* Selection=Player->GetSubsystem<UTSAVSelectionSubsystem>()) Selection->SelectActor(Rig.Riser);
			return Close();
		}
		TWeakObjectPtr<UTSAVCameraRiserWidget> Owner;
		TWeakObjectPtr<ATSAVEventScenery> Riser;
		FString Error;
		float Height=V::DefaultRise;
		int32 Side=0;
		bool bDeck=false;
	};
}

TSharedRef<SWidget> UTSAVCameraRiserWidget::RebuildWidget()
{
	return SNew(TSAVRiserEditor::SEditor).Owner(this);
}
