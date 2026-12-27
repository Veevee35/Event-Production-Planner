// Copyright TSAV. All Rights Reserved.
#pragma once

#include "Core/TSAVUnits.h"
#include "UI/TSAVDialogStyle.h"
#include "UI/TSAVCalculation.h"
#include "Widgets/Input/SNumericEntryBox.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Text/STextBlock.h"

namespace TSAVMeasure
{
	// These describe storage units. An open form binds the caption, value and limits
	// to the same conversion, without modifying the assembly when units change.
	enum class EKind { Centimeters, DetailCm, Meters, Kilograms, KgPerMeter };

	inline double Factor(EKind Kind)
	{
		switch (Kind)
		{
		case EKind::Centimeters: return TSAVUnits::ToDisplay(1.);
		case EKind::DetailCm: return TSAVUnits::Short(1.);
		case EKind::Meters: return TSAVUnits::ToDisplay(100.);
		case EKind::Kilograms: return TSAVUnits::ToWeight(1.);
		case EKind::KgPerMeter: return TSAVUnits::ToWeight(1.) / TSAVUnits::ToDisplay(100.);
		}
		return 1.;
	}

	inline FString Unit(EKind Kind)
	{
		if (Kind==EKind::Kilograms) return TSAVUnits::WeightUnit();
		if (Kind==EKind::KgPerMeter) return FString(TSAVUnits::WeightUnit())+TEXT("/")+TSAVUnits::DistanceUnit();
		if (Kind==EKind::DetailCm) return TSAVUnits::DetailUnit();
		return TSAVUnits::DistanceUnit();
	}

	inline TSharedRef<STextBlock> Caption(const FString& Name,EKind Kind)
	{
		return SNew(STextBlock).AutoWrapText(true).ColorAndOpacity(FLinearColor(.66f,.76f,.86f)).Text_Lambda([Name,Kind]
		{
			return FText::FromString(Name+TEXT(" (")+Unit(Kind)+TEXT(")"));
		});
	}

	template<class T>
	TSharedRef<SWidget> Input(EKind Kind,T& Raw,double Min,double Max,TFunction<void()> Changed={})
	{
		return SNew(SNumericEntryBox<double>).EditableTextBoxStyle(TSAVDialog::NumericStyle()).TypeInterface(MakeShared<TSAVCalc::TInterface<double>>())
			.MinValue_Lambda([Kind,Min]{return Min*Factor(Kind);})
			.MaxValue_Lambda([Kind,Max]{return Max*Factor(Kind);})
			.MinFractionalDigits(0).MaxFractionalDigits(4)
			.Value_Lambda([Kind,&Raw]{return double(Raw)*Factor(Kind);})
			.OnValueCommitted_Lambda([Kind,&Raw,Min,Max,Changed](double N,ETextCommit::Type)
			{
				const double Scale=Factor(Kind);
				if (!FMath::IsFinite(N) || FMath::Abs(N-double(Raw)*Scale)<=.00005001) return;
				Raw=T(FMath::Clamp(N/Scale,Min,Max));
				if (Changed) Changed();
			});
	}

	inline TSharedRef<SWidget> Distance(const FString& Name,float& Cm,double Min,double Max,EKind Kind=EKind::Centimeters)
	{
		return SNew(SHorizontalBox)
			+SHorizontalBox::Slot().FillWidth(1).VAlign(VAlign_Center)[Caption(Name,Kind)]
			+SHorizontalBox::Slot().AutoWidth()[SNew(SBox).WidthOverride(135)[Input(Kind,Cm,Min,Max)]];
	}
}
