// Copyright TSAV. All Rights Reserved.
#pragma once
#include "UI/TSAVMainWidget.h"
#include "UI/TSAVDialogStyle.h"
#include "Lighting/TSAVLightingShow.h"
#include "TSAVOutputPolicy.h"
#include "Widgets/SCompoundWidget.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SEditableTextBox.h"
#include "Widgets/Layout/SScrollBox.h"
#include "Widgets/Text/STextBlock.h"

class STSAVProduction final : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(STSAVProduction){}
		SLATE_ARGUMENT(UTSAVMainWidget*,Owner)
		SLATE_ARGUMENT(ETSAVMenuAction,Page)
	SLATE_END_ARGS()
	void Construct(const FArguments& Args);
	bool SupportsKeyboardFocus() const override {return true;}
	FReply OnKeyDown(const FGeometry&,const FKeyEvent& Event) override;
	FReply OnMouseButtonDown(const FGeometry&,const FPointerEvent&) override {return FReply::Handled();}
	FReply OnMouseWheel(const FGeometry&,const FPointerEvent&) override {return FReply::Handled();}
private:
	friend class UTSAVMainWidget;
	TWeakObjectPtr<UTSAVMainWidget> Host;
	TSharedPtr<SScrollBox> Body;
	TSharedPtr<SEditableTextBox> Search;
	FString Message;
	int32 MatchCount=0;
	UWorld* World() const;
	AActor* Selected() const;
	void Close();
	static TSharedRef<STextBlock> Label(const FString& Text,FLinearColor Color=TSAVDialog::Label,int32 FontSize=11);
	static TSharedRef<SButton> Button(const FString& Text,TFunction<void()> Action,FLinearColor Color=TSAVDialog::Surface);
	void Results(const FString& Query);
	void Outputs();
	void Lock();
	void Review(ETSAVOutput Output);
	FTSAVFocusMark Mark;
	FVector Target=FVector::ZeroVector;
	bool ConfirmDelete=false;
	TSharedPtr<SEditableTextBox> TitleField,Axes[3];
	TSharedPtr<SVerticalBox> Preview;
	void Positions();
	bool ReadMark();
	void ReviewAim(bool Apply);
	FString PreviewKey;
};
