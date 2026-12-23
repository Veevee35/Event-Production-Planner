// Copyright TSAV. All Rights Reserved.
#include "UI/TSAVCalculation.h"
#include "Math/BasicMathExpressionEvaluator.h"
#include <limits>

namespace TSAVCalc
{
	FText Hint()
	{
		return FText::FromString(TEXT("Enter a calculation like (12 + 4) / 2. Use +=, -=, *= or /= to adjust the current value."));
	}

	double FExpression::Apply(double Start) const
	{
		switch (Op)
		{
		case '+': return Start + Operand;
		case '-': return Start - Operand;
		case '*': return Start * Operand;
		case '/': return Start / Operand;
		default: return Operand;
		}
	}

	bool Parse(const FString& Input, FExpression& Out)
	{
		if (Input.Len() > 256) return false;
		FString Body = Input.TrimStartAndEnd();
		if (Body.IsEmpty()) return false;
		Body.ReplaceCharInline(0x00d7, '*');
		Body.ReplaceCharInline(0x00f7, '/');
		Body.ReplaceCharInline(0x2212, '-');
		TCHAR Op = 0;
		if (Body[0] == '=') Body.RightChopInline(1);
		else if (Body[0] == '+' || Body[0] == '*' || Body[0] == '/' || Body.StartsWith(TEXT("-=")))
		{
			Op = Body[0];
			Body.RightChopInline(Body.Len() > 1 && Body[1] == '=' ? 2 : 1);
		}

		// Restrict the engine evaluator to complete decimal literals and arithmetic.
		// Reject lone decimal points, unbalanced groups and nested assignments.
		bool bDigits = false, bPoint = false;
		int32 Depth = 0;
		const auto& Rules = ExpressionParser::GetLocalizedNumberFormattingRules();
		for (const TCHAR C : Body)
		{
			if (FChar::IsDigit(C) || Algo::Find(Rules.DigitCharacters,C)) { bDigits = true; continue; }
			if (C == '.' || C == Rules.DecimalSeparatorCharacter)
			{
				if (bPoint) return false;
				bPoint = true;
				continue;
			}
			if (bPoint && !bDigits) return false;
			bPoint = bDigits = false;
			if (C == '(') { if (++Depth > 24) return false; }
			else if (C == ')') { if (--Depth < 0) return false; }
			else if (!FChar::IsWhitespace(C) && C != '+' && C != '-' && C != '*' && C != '/') return false;
		}
		if (Depth != 0 || (bPoint && !bDigits) || Body.TrimStartAndEnd().IsEmpty()) return false;
		static const FBasicMathExpressionEvaluator Parser;
		const auto Result = Parser.Evaluate(*Body);
		if (!Result.IsValid() || !FMath::IsFinite(Result.GetValue()) || (Op == '/' && Result.GetValue() == 0)) return false;
		Out = {Result.GetValue(), Op};
		return true;
	}

	bool ResolveText(const FString& Input, const FString& Start, bool bWhole, bool bList, FString& Answer)
	{
		if (bList)
		{
			TArray<FString> Parts, Bases;
			Input.ParseIntoArray(Parts, TEXT(","), false);
			Start.ParseIntoArray(Bases, TEXT(","), false);
			if (Parts.Num() > 256) return false;
			for (int32 I=0; I<Parts.Num(); ++I)
			{
				if (Parts[I].TrimStartAndEnd().IsEmpty()) continue;
				FString Item;
				if (!ResolveText(Parts[I], Bases.IsValidIndex(I) ? Bases[I] : FString(), bWhole, false, Item)) return false;
				Parts[I] = Item;
			}
			Answer = FString::Join(Parts, TEXT(", "));
			return true;
		}
		const FString BaseText = Start.TrimStartAndEnd();
		// An empty optional field can mean Auto. Don't silently calculate from zero.
		const double Base = BaseText.IsNumeric() ? FCString::Atod(*BaseText) : std::numeric_limits<double>::quiet_NaN();
		if (bWhole)
		{
			int32 Value;
			if (!Evaluate(Input, Base, Value)) return false;
			Answer = FString::FromInt(Value);
		}
		else
		{
			double Value;
			if (!Evaluate(Input, Base, Value) || FMath::Abs(Value) > 1.e12) return false;
			Answer = FString::Printf(TEXT("%.10f"), Value);
			while (Answer.EndsWith(TEXT("0"))) Answer.LeftChopInline(1);
			if (Answer.EndsWith(TEXT("."))) Answer.LeftChopInline(1);
		}
		return true;
	}
}
