// Copyright TSAV. All Rights Reserved.
#include "UI/TSAVMathField.h"
#include "UI/TSAVCalculation.h"
#include "TSAVPrevisRuntime.h"
#include "Layout/WidgetPath.h"

void STSAVMathText::Construct(const FArguments& Args, ETSAVNumber InKind)
{
	SEditableTextBox::Construct(Args);
	Kind = InKind;
	if (Kind == ETSAVNumber::Text) return;
	Notify = OnTextCommitted;
	NotifyChanged = OnTextChanged;
	OnTextChanged.BindSP(this, &STSAVMathText::DraftChanged);
	OnTextCommitted.BindSP(this, &STSAVMathText::CommitInput);
	Start = GetText().ToString();
	SetToolTipText(TSAVCalc::Hint());
}

void STSAVMathText::DraftChanged(const FText& Input)
{
	// Don't let typing the first digit of a calculation resize the seating
	// plan, clear a panel preset or recalculate power before commit.
	if (!bWriting && !HasKeyboardFocus()) NotifyChanged.ExecuteIfBound(Input);
}

void STSAVMathText::OnFocusChanging(const FWeakWidgetPath& Old, const FWidgetPath& Next, const FFocusEvent& Event)
{
	SEditableTextBox::OnFocusChanging(Old, Next, Event);
	if (Next.ContainsWidget(this) && !Old.ContainsWidget(this)) Start = GetText().ToString();
}

void STSAVMathText::CommitInput(const FText& Input, ETextCommit::Type How)
{
	FString Value = Input.ToString().TrimStartAndEnd();
	if (Kind == ETSAVNumber::Guests && (Value.Len() == 5 || Value.Len() == 6) && Value[Value.Len()-4] == ',')
		Value.RemoveAt(Value.Len()-4,1);
	const bool bWhole = Kind == ETSAVNumber::Whole || Kind == ETSAVNumber::Guests || Kind == ETSAVNumber::Indices;
	const bool bList = Kind == ETSAVNumber::List || Kind == ETSAVNumber::Indices;
	FString Answer;
	if (How == ETextCommit::OnCleared || (!Value.IsEmpty() && !TSAVCalc::ResolveText(Value,Start,bWhole,bList,Answer)))
	{
		TGuardValue<bool> Guard(bWriting,true);
		SetText(FText::FromString(Start));
		if (How != ETextCommit::OnCleared) SetError(bWhole ? TEXT("Enter a whole number or a calculation with a whole result.") : TEXT("Check the calculation. Previous value kept."));
		return;
	}
	const bool bChanged = Start != Answer;
	Start = Answer;
	const FText Result = FText::FromString(Answer);
	if (Input.ToString() != Answer)
	{
		TGuardValue<bool> Guard(bWriting,true);
		SetText(Result);
	}
	if (bChanged) NotifyChanged.ExecuteIfBound(Result);
	Notify.ExecuteIfBound(Result, How);
}

TSharedRef<SWidget> UTSAVMathField::RebuildWidget()
{
	// UEditableTextBox::SynchronizeProperties applies the style, initial
	// value, hint, focus options and bindings to MyEditableTextBlock.
	MyEditableTextBlock = SNew(STSAVMathText, Kind)
		.OnTextChanged(BIND_UOBJECT_DELEGATE(FOnTextChanged, HandleOnTextChanged))
		.OnTextCommitted(BIND_UOBJECT_DELEGATE(FOnTextCommitted, HandleOnTextCommitted))
		.OnCursorMovedWithSelection(BIND_UOBJECT_DELEGATE(FOnCursorMovedWithSelection, HandleOnCursorMovedWithSelection));
	return MyEditableTextBlock.ToSharedRef();
}

#if !UE_BUILD_SHIPPING
bool STSAVMathText::CheckCalculations()
{
	int32 Changed=0;
	auto Field=SNew(STSAVMathText).Text(FText::FromString(TEXT("24"))).OnTextChanged_Lambda([&Changed](const FText&){++Changed;});
	auto Try=[&](const TCHAR* Formula, const TCHAR* Expected)
	{
		const FText TextIn=FText::FromString(Formula);
		Field->SetText(TextIn);
		Field->OnEditableTextCommitted(TextIn,ETextCommit::OnEnter);
		const FString Got=Field->GetText().ToString();
		if(Got==Expected)return true;
		UE_LOG(LogTSAVPrevisRuntime,Error,TEXT("TSAV_ARITHMETIC_FAIL '%s' expected '%s', got '%s'"),Formula,Expected,*Got);
		return false;
	};
	FString Result;
	if (TSAVCalc::ResolveText(TEXT("+2"),TEXT(""),false,false,Result) ||
		!TSAVCalc::ResolveText(TEXT("4 \u00D7 8 \u00F7 2 \u2212 1"),TEXT(""),false,false,Result) || Result!=TEXT("15")) return false;
	if (!Try(TEXT("+= 2*3"),TEXT("30")) || !Try(TEXT("-= (10-4)"),TEXT("24")) ||
		!Try(TEXT("*=1.5"),TEXT("36")) || !Try(TEXT("/2"),TEXT("18")) ||
		!Try(TEXT("= (2 + 3) / 2"),TEXT("2.5")) || !Try(TEXT("-12"),TEXT("-12")) ||
		!Try(TEXT("+3"),TEXT("-9")) || !Try(TEXT("20/(5-5)"),TEXT("-9")) ||
		!Try(TEXT("/= 0"),TEXT("-9")) || !Try(TEXT("12junk"),TEXT("-9"))) return false;
	TSAVCalc::TInterface<int32> Counts;
	FString List;
	const int32 Whole=Counts.FromString(TEXT("4 + 3*2"),0).Get(-1);
	const bool Fraction=Counts.FromString(TEXT("5/2"),0).IsSet();
	const bool Overflow=Counts.FromString(TEXT("999999*999999"),0).IsSet();
	const bool Partial=Counts.FromString(TEXT("1 +"),0).IsSet();
	if (!Changed || Whole!=10 || Fraction || Overflow || Partial ||
		!TSAVCalc::ResolveText(TEXT("2*4, +=1, -3"), TEXT("1, 4, 2"),false,true,List) || List!=TEXT("8, 5, -3"))
	{
		UE_LOG(LogTSAVPrevisRuntime,Error,TEXT("TSAV_ARITHMETIC_FAIL changes=%d whole=%d fraction=%d overflow=%d partial=%d list='%s'"),Changed,Whole,Fraction,Overflow,Partial,*List);
		return false;
	}
	return true;
}
#endif
