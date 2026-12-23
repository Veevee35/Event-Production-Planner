// Copyright TSAV. All Rights Reserved.
#pragma once

#include "CoreMinimal.h"
#include "Widgets/Input/NumericTypeInterface.h"

namespace TSAVCalc
{
	// Parse the right side once. A selection may have a different starting
	// value for every fixture, cabinet, zone or programmer channel.
	struct FExpression
	{
		double Operand = 0;
		TCHAR Op = 0;
		double Apply(double Start) const;
	};

	bool Parse(const FString& Input, FExpression& Out);
	FText Hint();
	bool ResolveText(const FString& Input, const FString& Start, bool bWhole, bool bList, FString& Answer);

	template<typename T>
	bool Evaluate(const FString& Input, double Start, T& Out)
	{
		FExpression Expression;
		if (!Parse(Input, Expression)) return false;
		double Value = Expression.Apply(Start);
		if (!FMath::IsFinite(Value)) return false;
		if constexpr (std::is_integral_v<T>)
		{
			if (!FMath::IsNearlyEqual(Value, FMath::RoundToDouble(Value), 1.e-9)) return false;
			Value = FMath::RoundToDouble(Value);
		}
		if (Value < double(TNumericLimits<T>::Lowest()) || Value > double(TNumericLimits<T>::Max())) return false;
		Out = static_cast<T>(Value);
		return true;
	}

	// Keep Slate's normal value display, precision settings and spin gestures.
	template<typename T>
	struct TInterface final : TDefaultNumericTypeInterface<T>
	{
		virtual TOptional<T> FromString(const FString& Input, const T& Start) override
		{
			T Answer;
			if (!Evaluate(Input, Start, Answer)) return {};
			return Answer;
		}
		virtual bool IsCharacterValid(TCHAR C) const override
		{
			// Validate the entire input at commit, including pasted text. Truncating
			// a paste at the first unexpected character can apply a partial edit.
			return C >= ' ';
		}
	};
}
