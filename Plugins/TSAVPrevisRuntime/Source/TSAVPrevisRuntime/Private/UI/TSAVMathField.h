// Copyright TSAV. All Rights Reserved.
#pragma once

#include "Components/EditableTextBox.h"
#include "Widgets/Input/SEditableTextBox.h"
#include "TSAVMathField.generated.h"

enum class ETSAVNumber : uint8 { Text, Real, Whole, Guests, List, Indices };

// Unbound draft fields in forms. Preserve the original text until commit,
// even when the form provides live feedback for every keystroke.
class STSAVMathText final : public SEditableTextBox
{
public:
	void Construct(const FArguments& Args, ETSAVNumber InKind = ETSAVNumber::Real);
	virtual void OnFocusChanging(const FWeakWidgetPath& Old, const FWidgetPath& Next, const FFocusEvent& Event) override;
#if !UE_BUILD_SHIPPING
	static bool CheckCalculations();
#endif
private:
	FString Start;
	ETSAVNumber Kind = ETSAVNumber::Real;
	FOnTextCommitted Notify;
	FOnTextChanged NotifyChanged;
	bool bWriting = false;
	void DraftChanged(const FText& Input);
	void CommitInput(const FText& Input, ETextCommit::Type How);
};

// Share the same Slate entry behaviour in UMG inspector and LED forms.
UCLASS()
class UTSAVMathField final : public UEditableTextBox
{
	GENERATED_BODY()
public:
	ETSAVNumber Kind = ETSAVNumber::Real;
protected:
	virtual TSharedRef<SWidget> RebuildWidget() override;
};
