// Copyright TSAV. All Rights Reserved.
#include "UI/TSAVHousePanel.h"
#include "UI/TSAVCalculation.h"

#include "Core/TSAVUnits.h"
#include "Engine/World.h"
#include "Framework/Application/SlateApplication.h"
#include "Lighting/TSAVHouseLights.h"
#include "Lighting/TSAVFader.h"
#include "Misc/App.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "Rendering/DrawElements.h"
#include "Styling/CoreStyle.h"
#include "TSAVPrevisRuntime.h"
#include "UI/TSAVDialogStyle.h"
#include "UI/TSAVDragReview.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SEditableTextBox.h"
#include "Widgets/Input/SNumericEntryBox.h"
#include "UI/STSAVLightFader.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SScrollBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SCompoundWidget.h"
#include "Widgets/SLeafWidget.h"
#include "Widgets/SWindow.h"
#include "Widgets/Text/STextBlock.h"

namespace TSAVHousePanel
{
	static const FLinearColor Ink(.013f,.024f,.041f),Card(.03f,.05f,.078f),Button(.08f,.13f,.18f),
		Active(.035f,.235f,.22f),White(.89f,.94f,1),Muted(.55f,.69f,.78f),Mint(.16f,.87f,.74f),Amber(1,.66f,.29f);
	static FSlateFontInfo Font(int32 Size=11,bool Bold=false){return FCoreStyle::GetDefaultFontStyle(Bold?"Bold":"Regular",Size);}
	static FText Text(const FString& Value){return FText::FromString(Value);}
	static const FSlateBrush* Fill(){return FCoreStyle::Get().GetBrush("WhiteBrush");}

	static TSharedRef<SWidget> Label(const FString& Value,FLinearColor Color=White,int32 Size=11,bool Bold=false)
	{
		return SNew(STextBlock).Font(Font(Size,Bold)).ColorAndOpacity(Color).Text(Text(Value)).AutoWrapText(true);
	}
	static TSharedRef<SWidget> Action(const FString& Value,TFunction<void()> Run)
	{
		return SNew(SButton).ButtonStyle(TSAVDialog::ButtonStyle()).ContentPadding(FMargin(6,7)).HAlign(HAlign_Center)
			.ButtonColorAndOpacity(Button).OnClicked_Lambda([Run=MoveTemp(Run)]{Run();return FReply::Handled();})
			[SNew(STextBlock).Font(Font(10,true)).Text(Text(Value)).ColorAndOpacity(White)];
	}

	// Each dot represents one ceiling fixture. The colour previews its actual output,
	// while the label above it always shows the programmed zone level.
	class SCeilingDots final : public SLeafWidget
	{
	public:
		SLATE_BEGIN_ARGS(SCeilingDots) {} SLATE_END_ARGS()
		void Construct(const FArguments&,UTSAVHouseLights* InHouse,int32 InIndex,FIntPoint InCount)
		{
			House=InHouse; Index=InIndex; Count=InCount;
			SetVisibility(EVisibility::HitTestInvisible);
			ForceVolatile(true);
		}
		virtual FVector2D ComputeDesiredSize(float) const override {return FVector2D(10,16);}
		virtual int32 OnPaint(const FPaintArgs&,const FGeometry& G,const FSlateRect&,
			FSlateWindowElementList& Out,int32 Layer,const FWidgetStyle&,bool) const override
		{
			if(!House.IsValid())return Layer;
			const auto& S=House->GetSettings();
			if(!S.Zones.IsValidIndex(Index) || Count.X<=0 || Count.Y<=0)return Layer;
			const auto& Z=S.Zones[Index];
			const float Level=S.Output(Index);
			const FLinearColor Tint=FMath::Lerp(FLinearColor(.11f,.16f,.20f),
				FLinearColor::MakeFromColorTemperature(Z.Kelvin),FMath::Sqrt(Level));
			const float DX=G.GetLocalSize().X/Count.Y,DY=G.GetLocalSize().Y/Count.X;
			const float D=FMath::Min(8.f,.55f*FMath::Min(DX,DY));
			for(int32 Row=0;Row<Count.X;++Row)for(int32 Col=0;Col<Count.Y;++Col)
			{
				const FVector2f P((Col+.5f)*DX-.5f*D,(Row+.5f)*DY-.5f*D);
				FSlateDrawElement::MakeBox(Out,Layer,G.ToPaintGeometry(FVector2f(D,D),FSlateLayoutTransform(P)),
					Fill(),ESlateDrawEffect::None,Tint);
			}
			return Layer;
		}
	private:
		TWeakObjectPtr<UTSAVHouseLights> House;
		int32 Index=0;
		FIntPoint Count=FIntPoint::ZeroValue;
	};

	class SHouseDesk final : public SCompoundWidget
	{
		enum class EFader { Master, Level, Kelvin };
		TWeakObjectPtr<UTSAVHouseLights> House;
		TSharedPtr<SVerticalBox> Map;
		bool bAllZones=false;
		TOptional<EFader> ActiveFader;
		FTSAVFader Drag;
#if !UE_BUILD_SHIPPING
		TSharedPtr<SSlider> MasterSlider,LevelSlider;
#endif
		FIntPoint Grid=FIntPoint::ZeroValue,Layout=FIntPoint::ZeroValue;
		TArray<int32> Selected{0};

		const FTSAVHouseSettings& Settings() const
		{
			static const FTSAVHouseSettings Empty;
			return House.IsValid()?House->GetSettings():Empty;
		}
		bool Ready() const {return House.IsValid() && House->HasRoom() && !House->IsOverLimit();}
		void Toggle()
		{
			if(!Ready())return;
			auto S=Settings();
			S.bEnabled=!S.bEnabled;
			House->SetSettings(S);
		}
		void Resize(int32 Rows,int32 Columns)
		{
			if(!Ready())return;
			auto S=Settings();
			S.Resize(Rows,Columns);
			House->SetSettings(S);
			RefreshMap();
		}
		void Select(int32 I,bool bAdd)
		{
			if(!bAdd)Selected.Reset();
			if(!Selected.Contains(I))Selected.Add(I);
			else if(Selected.Num()>1)Selected.Remove(I);
		}
		void SelectAll()
		{
			Selected.Reset();
			for(int32 I=0;I<Settings().Zones.Num();++I)Selected.Add(I);
		}
		bool Includes(int32 Index) const {return bAllZones || Selected.Contains(Index);}
		FText OutputLabel() const
		{
			const auto& S=Settings();
			if(!Ready() || !S.bEnabled)return Text(TEXT("Grid off. Enable auto house lights to see changes."));
			if(S.bBlackout)return Text(TEXT("Blackout active. Choose Restore to see changes."));
			if(S.Master<=0)return Text(TEXT("Master at 0%. Raise it to see changes."));
			float Low=1.f,High=0.f;
			for(int32 I=0;I<S.Zones.Num();++I)if(Includes(I))
			{
				const float V=S.Output(I);
				Low=FMath::Min(Low,V);
				High=FMath::Max(High,V);
			}
			return Text(FMath::IsNearlyEqual(Low,High)?
				FString::Printf(TEXT("Output after master    %.0f%%"),100.f*High):
				FString::Printf(TEXT("Output after master    %.0f%% to %.0f%%"),100.f*Low,100.f*High));
		}
		FText ZoneName(int32 I) const
		{
			const auto& Zones=Settings().Zones;
			if(!Zones.IsValidIndex(I))return FText::GetEmpty();
			return Text(Zones[I].Name.IsEmpty()?FString::Printf(TEXT("Zone %d"),I+1):Zones[I].Name);
		}
		void Rename(const FText& Name)
		{
			if(!Ready() || Selected.Num()!=1)return;
			auto S=Settings();
			if(!S.Zones.IsValidIndex(Selected[0]))return;
			S.Zones[Selected[0]].Name=Name.ToString().TrimStartAndEnd().Left(48);
			House->SetSettings(S);
		}
		TOptional<float> Read(EFader Fader,bool bAllowMixed) const
		{
			const auto& S=Settings();
			if(Fader==EFader::Master)return S.Master*100.f;
			TOptional<float> First;
			for(int32 I=0;I<S.Zones.Num();++I)if(Includes(I))
			{
				const float Value=Fader==EFader::Kelvin?S.Zones[I].Kelvin:S.Zones[I].Level*100.f;
				if(!bAllowMixed)return Value;
				if(First.IsSet() && !FMath::IsNearlyEqual(Value,First.GetValue()))return {};
				First=Value;
			}
			return First;
		}
		void Write(EFader Fader,float Value)
		{
			if(!Ready() || !FMath::IsFinite(Value))return;
			auto S=Settings();
			Value=Fader==EFader::Kelvin?FMath::Clamp(Value,2200.f,6500.f):FMath::Clamp(Value,0.f,100.f);
			if(Fader==EFader::Master)S.Master=Value/100.f;
			else for(int32 I=0;I<S.Zones.Num();++I)if(Includes(I))
			{
				if(Fader==EFader::Kelvin)S.Zones[I].Kelvin=Value;
				else S.Zones[I].Level=Value/100.f;
			}
			House->SetSettings(S);
		}
		void BeginFader(EFader Fader)
		{
			if(!Ready())return;
			if(ActiveFader.IsSet())EndFader(ActiveFader.GetValue());
			ActiveFader=Fader;
			House->BeginEdit();
			const auto& S=Settings();
			Drag.Reset(S.Zones.Num());
			if(Fader==EFader::Master){Drag.Position=S.Master;return;}
			for(int32 I=0;I<S.Zones.Num();++I)if(Includes(I))
			{
				const auto& Zone=S.Zones[I];
				Drag.Include(I,Fader==EFader::Kelvin?(Zone.Kelvin-2200.f)/4300.f:Zone.Level);
			}
			if(!Drag.bMixed)Drag.Position=Fader==EFader::Kelvin?(Read(Fader,false).Get(2200.f)-2200.f)/4300.f:Read(Fader,false).Get(0.f)/100.f;
		}
		void MoveFader(EFader Fader,float Fraction)
		{
			if(!Ready() || ActiveFader!=Fader || !FMath::IsFinite(Fraction))return;
			const bool bKelvin=Fader==EFader::Kelvin;
			Drag.Position=FMath::Clamp(Fraction,0.f,1.f);
			if(!Drag.bMixed)
			{
				Write(Fader,bKelvin?FMath::GridSnap(2200.f+4300.f*Drag.Position,50.f):FMath::RoundToFloat(100.f*Drag.Position));
				return;
			}
			// Snap the offset, preserving each zone's original precision.
			auto S=Settings();
			const float Delta=FTSAVFader::Offset(Drag.Position);
			Drag.Position=.5f+.5f*(bKelvin?FMath::GridSnap(4300.f*Delta,50.f)/4300.f:FMath::RoundToFloat(100.f*Delta)/100.f);
			for(int32 I=0;I<S.Zones.Num();++I)if(Drag.Includes(I))
			{
				if(bKelvin)S.Zones[I].Kelvin=FMath::RoundToFloat(2200.f+4300.f*Drag.At(I));
				else S.Zones[I].Level=Drag.At(I);
			}
			House->SetSettings(S);
		}
		void EndFader(EFader Fader)
		{
			if(ActiveFader!=Fader)return;
			ActiveFader.Reset();
			Drag.Reset();
			if(House.IsValid())House->EndEdit();
		}
		TSharedRef<SWidget> Slider(const TCHAR* Caption,EFader Fader)
		{
			const bool bKelvin=Fader==EFader::Kelvin;
			const float Low=bKelvin?2200.f:0.f,High=bKelvin?6500.f:100.f;
			// Match the fixture desk's normalized faders. Only the numeric
			// box, labels and Write() use percentages or degrees Kelvin.
			const float Range=High-Low;
			const auto Control=SNew(STSAVLightFader).PreventThrottling(true).IsFocusable(false)
				.SliderBarColor(Button).SliderHandleColor(bKelvin?Amber:Mint)
				.StepSize((bKelvin?50.f:1.f)/Range)
				.ToolTipText(Text(TEXT("Drag mixed values from center. Type a number to match the selected zones.")))
				.Value_Lambda([this,Fader,Low,Range]
				{
					if(ActiveFader==Fader)return Drag.Position;
					return (Read(Fader,true).Get(Low+Range*FTSAVFader::Center)-Low)/Range;
				})
				.OnMouseCaptureBegin_Lambda([this,Fader]{BeginFader(Fader);})
				.OnMouseCaptureEnd_Lambda([this,Fader]{EndFader(Fader);})
				.OnValueChanged_Lambda([this,Fader](float Fraction){MoveFader(Fader,Fraction);});
#if !UE_BUILD_SHIPPING
			if(Fader==EFader::Master)MasterSlider=Control;
			if(Fader==EFader::Level)LevelSlider=Control;
#endif
			return SNew(SHorizontalBox)
				+SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
				[SNew(STextBlock).Font(Font(10,true)).Text(Text(Caption)).ColorAndOpacity(White)]
				+SHorizontalBox::Slot().FillWidth(1).Padding(8,0).VAlign(VAlign_Center)[Control]
				+SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
				[SNew(SBox).WidthOverride(66)
					[SNew(SNumericEntryBox<float>).EditableTextBoxStyle(TSAVDialog::NumericStyle()).TypeInterface(MakeShared<TSAVCalc::TInterface<float>>()).AllowSpin(false).MinValue(Low).MaxValue(High).MaxFractionalDigits(0)
						.UndeterminedString(Text(TEXT("Mixed")))
						.Value_Lambda([this,Fader]{return Read(Fader,true);})
						.OnUndeterminedValueCommitted_Lambda([this,Fader,bKelvin,Low,High](FText Input,ETextCommit::Type How)
						{
							TSAVCalc::FExpression Formula;
							if(!Ready() || How==ETextCommit::OnCleared || (ActiveFader.IsSet() && How!=ETextCommit::OnEnter) ||
								!TSAVCalc::Parse(Input.ToString(),Formula))return;
							if(ActiveFader.IsSet())EndFader(ActiveFader.GetValue());
							auto S=Settings();
							for(int32 I=0; I<S.Zones.Num(); ++I)if(Includes(I))
							{
								auto& Zone=S.Zones[I];
								const auto N=Formula.Apply(bKelvin?Zone.Kelvin:100.*Zone.Level);
								const float Value=float(FMath::Clamp(N,double(Low),double(High)));
								if(bKelvin)Zone.Kelvin=Value;
								else Zone.Level=Value/100.f;
							}
							House->SetSettings(S);
						})
						.OnValueCommitted_Lambda([this,Fader](float V,ETextCommit::Type How)
						{
							if(How==ETextCommit::OnCleared || (ActiveFader.IsSet() && How!=ETextCommit::OnEnter))return;
							if(ActiveFader.IsSet())EndFader(ActiveFader.GetValue());
							Write(Fader,V);
						})]];
		}
		TSharedRef<SWidget> Axis(bool bRows)
		{
			const auto Count=[this,bRows]{return bRows?Settings().Rows:Settings().Columns;};
			auto Step=[this,bRows,Count](int32 D)
			{
				return SNew(SBox).WidthOverride(32).IsEnabled_Lambda([this,bRows,Count,D]
				{
					const int32 N=Count()+D;
					return N>=1 && (D<0 || N<=FMath::Min(8,bRows?Grid.X:Grid.Y));
				})[Action(D<0?TEXT("-"):TEXT("+"),[this,bRows,D]
				{
					Resize(Settings().Rows+(bRows?D:0),Settings().Columns+(bRows?0:D));
				})];
			};
			return SNew(SHorizontalBox)
				+SHorizontalBox::Slot().FillWidth(1).VAlign(VAlign_Center)
				[Label(bRows?TEXT("Rows   /   front to rear"):TEXT("Columns   /   left to right"),Muted,10)]
				+SHorizontalBox::Slot().AutoWidth()[Step(-1)]
				+SHorizontalBox::Slot().AutoWidth().Padding(12,0).VAlign(VAlign_Center)
				[SNew(STextBlock).Font(Font(12,true)).ColorAndOpacity(White).Text_Lambda([Count]{return FText::AsNumber(Count());})]
				+SHorizontalBox::Slot().AutoWidth()[Step(1)];
		}
		TSharedRef<SWidget> Tile(int32 I,FIntPoint Count)
		{
			return SNew(SButton).ButtonStyle(TSAVDialog::ButtonStyle()).ContentPadding(FMargin(5,4))
				.ButtonColorAndOpacity_Lambda([this,I]{return FSlateColor(Selected.Contains(I)?Active:Ink);})
				.ToolTipText_Lambda([this,I,Count]
				{
					return Text(FString::Printf(TEXT("%s    /    %d lights"),*ZoneName(I).ToString(),Count.X*Count.Y));
				})
				.OnClicked_Lambda([this,I]
				{
					const auto Keys=FSlateApplication::Get().GetModifierKeys();
					Select(I,Keys.IsShiftDown() || Keys.IsControlDown());
					return FReply::Handled();
				})
				[SNew(SVerticalBox)
					+SVerticalBox::Slot().AutoHeight()
					[SNew(SHorizontalBox)
						+SHorizontalBox::Slot().FillWidth(1)
						[SNew(STextBlock).Font(Font(10,true)).ColorAndOpacity(White)
							.OverflowPolicy(ETextOverflowPolicy::Ellipsis).Text_Lambda([this,I]{return ZoneName(I);})]
						+SHorizontalBox::Slot().AutoWidth()
						[SNew(STextBlock).Font(Font(9,true)).ColorAndOpacity(Mint)
							.Text_Lambda([this,I,Count]
							{
								if(!Count.X || !Count.Y)return Text(TEXT("Empty"));
								const auto& Zones=Settings().Zones;
								return Zones.IsValidIndex(I)?Text(FString::Printf(TEXT("%.0f%%"),Zones[I].Level*100)):FText::GetEmpty();
							})]]
					+SVerticalBox::Slot().FillHeight(1)[SNew(SCeilingDots,House.Get(),I,Count)]];
		}
		// Only a topology change replaces the tiles. Level, temperature and names stay bound.
		void RefreshMap()
		{
			const auto& S=Settings();
			const FIntPoint Size=Ready()?House->GridSize():FIntPoint::ZeroValue;
			const FIntPoint Shape(S.Rows,S.Columns);
			if(Grid==Size && Layout==Shape)return;
			Grid=Size;
			Layout=Shape;
			if(!Map)return;
			Selected={0};
			Map->ClearChildren();
			if(!Ready())return;
			TArray<int32> Rows,Columns;
			Rows.Init(0,S.Rows);
			Columns.Init(0,S.Columns);
			for(int32 R=0;R<Grid.X;++R)++Rows[S.ZoneAt(R,0,Grid)/S.Columns];
			for(int32 C=0;C<Grid.Y;++C)++Columns[S.ZoneAt(0,C,Grid)%S.Columns];
			for(int32 R=0;R<S.Rows;++R)
			{
				auto Line=SNew(SHorizontalBox);
				for(int32 C=0;C<S.Columns;++C)
					Line->AddSlot().FillWidth(1).Padding(2)[Tile(R*S.Columns+C,FIntPoint(Rows[R],Columns[C]))];
				Map->AddSlot().FillHeight(1)[Line];
			}
		}
		TSharedRef<SWidget> Master()
		{
			return SNew(SBorder).BorderImage(Fill()).BorderBackgroundColor(Card).Padding(15)
			[SNew(SVerticalBox)
				+SVerticalBox::Slot().AutoHeight().Padding(0,0,0,12)
				[SNew(SHorizontalBox)
					+SHorizontalBox::Slot().FillWidth(1).VAlign(VAlign_Center)[Label(TEXT("House master"),White,14,true)]
					+SHorizontalBox::Slot().AutoWidth()
					[SNew(SButton).ButtonStyle(TSAVDialog::ButtonStyle()).ContentPadding(FMargin(10,7))
						.ButtonColorAndOpacity_Lambda([this]{return FSlateColor(Settings().bBlackout?Amber:Button);})
						.OnClicked_Lambda([this]{if(Ready())House->Blackout(!Settings().bBlackout);return FReply::Handled();})
						[SNew(STextBlock).Font(Font(10,true))
							.ColorAndOpacity_Lambda([this]{return FSlateColor(Settings().bBlackout?Ink:White);})
							.Text_Lambda([this]{return Text(Settings().bBlackout?TEXT("Restore"):TEXT("Blackout"));})]]]
				+SVerticalBox::Slot().AutoHeight()[Slider(TEXT("Level %"),EFader::Master)]];
		}
		TSharedRef<SWidget> Zones()
		{
			return SNew(SBorder).BorderImage(Fill()).BorderBackgroundColor(Card).Padding(15)
			[SNew(SVerticalBox)
				+SVerticalBox::Slot().AutoHeight().Padding(0,0,0,10)[Label(TEXT("Zone layout"),White,14,true)]
				+SVerticalBox::Slot().AutoHeight()[Axis(true)]
				+SVerticalBox::Slot().AutoHeight().Padding(0,5,0,0)[Axis(false)]];
		}
		TSharedRef<SWidget> Inspector()
		{
			auto Body=SNew(SVerticalBox);
			if(bAllZones)
			{
				Body->AddSlot().AutoHeight()[Label(TEXT("All zones"),Mint,13,true)];
				Body->AddSlot().AutoHeight().Padding(0,5,0,0)
					[Label(TEXT("Drag mixed values from center to adjust all zones. Type a value or use a preset to match them."),Muted)];
			}
			else Body->AddSlot().AutoHeight()[SNew(SVerticalBox)
				+SVerticalBox::Slot().AutoHeight().Padding(0,0,0,10)
				[SNew(SHorizontalBox)
					+SHorizontalBox::Slot().FillWidth(1).VAlign(VAlign_Center)
					[SNew(STextBlock).Font(Font(13,true)).ColorAndOpacity(Mint).AutoWrapText(true)
						.Text_Lambda([this]{return Text(Selected.Num()==1?FString::Printf(TEXT("Zone %d"),Selected[0]+1):
							FString::Printf(TEXT("%d zones"),Selected.Num()));})]
					+SHorizontalBox::Slot().AutoWidth()[Action(TEXT("Select all"),[this]{SelectAll();})]]
				+SVerticalBox::Slot().AutoHeight()
				[SNew(SEditableTextBox).Style(TSAVDialog::FieldStyle()).Padding(FMargin(8,6)).Font(Font(11)).IsEnabled_Lambda([this]{return Selected.Num()==1;})
					.Text_Lambda([this]{return Selected.Num()==1?ZoneName(Selected[0]):Text(TEXT("Multiple zones"));})
					.HintText(Text(TEXT("Zone name"))).ToolTipText(Text(TEXT("Rename a single zone")))
					.OnTextCommitted_Lambda([this](const FText& Name,ETextCommit::Type How){if(How!=ETextCommit::OnCleared)Rename(Name);})]];
			Body->AddSlot().AutoHeight()[SNew(SVerticalBox)
				+SVerticalBox::Slot().AutoHeight().Padding(0,10)[Slider(TEXT("Level %"),EFader::Level)]
				+SVerticalBox::Slot().AutoHeight()
				[SNew(SHorizontalBox)
					+SHorizontalBox::Slot().FillWidth(1)[Action(TEXT("Off"),[this]{Write(EFader::Level,0);})]
					+SHorizontalBox::Slot().FillWidth(1).Padding(5,0)[Action(TEXT("50%"),[this]{Write(EFader::Level,50);})]
					+SHorizontalBox::Slot().FillWidth(1)[Action(TEXT("Full"),[this]{Write(EFader::Level,100);})]]
				+SVerticalBox::Slot().AutoHeight().Padding(0,8,0,0)
				[SNew(STextBlock).Font(Font(10,true)).AutoWrapText(true).Text_Lambda([this]{return OutputLabel();})
					.ColorAndOpacity_Lambda([this]{const auto& S=Settings();return FSlateColor(!S.bEnabled || S.bBlackout || S.Master<=0?Amber:Mint);})]
				+SVerticalBox::Slot().AutoHeight().Padding(0,12,0,10)[Slider(TEXT("White K"),EFader::Kelvin)]
				+SVerticalBox::Slot().AutoHeight()
				[SNew(SHorizontalBox)
					+SHorizontalBox::Slot().FillWidth(1)[Action(TEXT("Warm"),[this]{Write(EFader::Kelvin,2700);})]
					+SHorizontalBox::Slot().FillWidth(1).Padding(5,0)[Action(TEXT("Neutral"),[this]{Write(EFader::Kelvin,4000);})]
					+SHorizontalBox::Slot().FillWidth(1)[Action(TEXT("Cool"),[this]{Write(EFader::Kelvin,5600);})]]];
			return SNew(SBorder).BorderImage(Fill()).BorderBackgroundColor(Card).Padding(15)[Body];
		}
		TSharedRef<SWidget> AllLights()
		{
			return SNew(SScrollBox)+SScrollBox::Slot()
			[SNew(SVerticalBox)
				+SVerticalBox::Slot().AutoHeight()
				[SNew(STextBlock).Font(Font(15,true)).ColorAndOpacity(Mint).AutoWrapText(true)
					.Text_Lambda([this]
					{
						if(!Ready())return Text(TEXT("House lights"));
						const FIntPoint Size=House->GridSize();
						return Text(FString::Printf(TEXT("%d house lights selected"),Size.X*Size.Y));
					})]
				+SVerticalBox::Slot().AutoHeight().Padding(0,8)
				[SNew(SBox).Visibility_Lambda([this]{return Ready()?EVisibility::Collapsed:EVisibility::Visible;})
					[Label(TEXT("Build a room or set the floor, walls and ceiling of your venue. The grid supports up to 4,096 lights."),Muted)]]
				+SVerticalBox::Slot().AutoHeight()
				[SNew(SVerticalBox).Visibility_Lambda([this]{return Ready()?EVisibility::Visible:EVisibility::Collapsed;})
					+SVerticalBox::Slot().AutoHeight()
					[SNew(SButton).ButtonStyle(TSAVDialog::ButtonStyle()).ContentPadding(FMargin(8,8)).HAlign(HAlign_Center)
						.ButtonColorAndOpacity_Lambda([this]{return FSlateColor(Settings().bEnabled?Active:Button);})
						.OnClicked_Lambda([this]{Toggle();return FReply::Handled();})
						[SNew(STextBlock).Font(Font(11,true)).ColorAndOpacity(White)
							.Text_Lambda([this]{return Text(Settings().bEnabled?TEXT("Auto house lights   ON"):TEXT("Enable auto house lights"));})]]
					+SVerticalBox::Slot().AutoHeight().Padding(0,10)[Master()]
					+SVerticalBox::Slot().AutoHeight()[Inspector()]]];
		}
		TSharedRef<SWidget> Header()
		{
			return SNew(SBorder).BorderImage(Fill()).BorderBackgroundColor(Card).Padding(15)
			[SNew(SHorizontalBox)
				+SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0,0,16,0)
				[SNew(SButton).ButtonStyle(TSAVDialog::ButtonStyle()).ContentPadding(FMargin(14,10))
					.IsEnabled_Lambda([this]{return Ready();})
					.ButtonColorAndOpacity_Lambda([this]{return FSlateColor(Ready() && Settings().bEnabled?Mint:Button);})
					.OnClicked_Lambda([this]{Toggle();return FReply::Handled();})
					[SNew(STextBlock).Font(Font(12,true))
						.ColorAndOpacity_Lambda([this]{return FSlateColor(Ready() && Settings().bEnabled?Ink:White);})
						.Text_Lambda([this]{return Text(Ready() && Settings().bEnabled?TEXT("Auto house lights   ON"):TEXT("Auto house lights   OFF"));})]]
				+SHorizontalBox::Slot().FillWidth(1).VAlign(VAlign_Center)
				[SNew(STextBlock).Font(Font(11)).AutoWrapText(true)
					.ColorAndOpacity_Lambda([this]{return FSlateColor(!Ready() || (Settings().bEnabled && Settings().bBlackout)?Amber:Muted);})
					.Text_Lambda([this]
					{
						if(!House.IsValid() || !House->HasRoom())return Text(TEXT("Build an indoor room or set the floor, walls and ceiling for an imported venue."));
						if(House->IsOverLimit())return Text(TEXT("This room exceeds the limit of 4,096 ceiling lights at 10 ft spacing."));
						if(!Settings().bEnabled)return Text(TEXT("Turn on the ceiling grid to replace the room fill. You can set up zones before switching on."));
						if(Settings().bBlackout)return Text(TEXT("House blackout is active. Choose Restore to bring back the programmed levels."));
						return Text(TEXT("Room fill is off. The ceiling grid and your show lights are active."));
					})]];
		}
		TSharedRef<SWidget> Plan()
		{
			return SNew(SBorder).BorderImage(Fill()).BorderBackgroundColor(Card).Padding(15)
			[SNew(SVerticalBox)
				+SVerticalBox::Slot().AutoHeight()
				[SNew(STextBlock).Font(Font(14,true)).ColorAndOpacity(White).AutoWrapText(true)
					.Text_Lambda([this]{return Text(FString::Printf(TEXT("Ceiling grid    /    %d lights"),Grid.X*Grid.Y));})]
				+SVerticalBox::Slot().AutoHeight().Padding(0,6,0,12)
				[SNew(STextBlock).Font(Font(10)).ColorAndOpacity(Muted).AutoWrapText(true)
					.Text_Lambda([this]
					{
						return Ready()?Text(FString::Printf(TEXT("%d x %d    /    Centered every %s    /    %s ceiling"),
							Grid.X,Grid.Y,*TSAVUnits::Length(UTSAVHouseLights::PitchCm,TSAVUnits::Feet()?0:3),
							*TSAVUnits::Length(House->CeilingHeight(),1))):FText::GetEmpty();
					})]
				+SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Center)
				[SNew(STextBlock).Font(Font(10,true)).ColorAndOpacity(Muted).Text(Text(TEXT("FRONT   /   STAGE")))]
				+SVerticalBox::Slot().FillHeight(1).Padding(0,5)
				[SNew(SBox).MinDesiredHeight_Lambda([this]{return FOptionalSize(FMath::Max(310.f,Layout.X*54.f));})
					[SAssignNew(Map,SVerticalBox)]]
				+SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Center)[Label(TEXT("REAR"),Muted,10,true)]
				+SVerticalBox::Slot().AutoHeight().Padding(0,10,0,0)
				[Label(TEXT("Click a zone to edit it. Shift-click to add or remove zones. Dots show light output after the master."),Muted,10)]];
		}

#if !UE_BUILD_SHIPPING
		bool CheckPanel()
		{
			if(!Ready() || Grid.X<3 || Grid.Y<2)return false;
			if(!Settings().bEnabled)Toggle();
			Resize(3,2);
			Select(0,false);Rename(Text(TEXT("Stage wash")));
			Select(1,true);Write(EFader::Level,15);Write(EFader::Kelvin,4000);
			Select(4,false);Select(5,true);Write(EFader::Level,65);
			SelectAll();
			if(!Settings().bEnabled || Settings().Zones.Num()!=6 || Selected.Num()!=6 || Read(EFader::Level,true).IsSet() ||
				Settings().Zones[0].Name!=TEXT("Stage wash") || Settings().Zones[1].Kelvin!=4000 ||
				!FMath::IsNearlyEqual(Settings().Zones[0].Level,.15f,.000001f) ||
				!FMath::IsNearlyEqual(Settings().Zones[5].Level,.65f,.000001f))return false;
			Select(2,false);
			const auto Saved=Settings();
			const auto Quick=SNew(SHouseDesk,House.Get(),true);
			Quick->BeginFader(EFader::Level);
			Quick->MoveFader(EFader::Level,.75f);
			if(!FMath::IsNearlyEqual(Settings().Zones[0].Level,.65f,.0001f) || Settings().Zones[5].Level!=1.f)return false;
			Quick->MoveFader(EFader::Level,.35f);
			Quick->EndFader(EFader::Level);
			if(Settings().Zones[0].Level!=0.f || !FMath::IsNearlyEqual(Settings().Zones[5].Level,.35f,.0001f))return false;
			Select(5,false);
			Write(EFader::Kelvin,6100);
			Select(0,true);
			BeginFader(EFader::Kelvin);
			MoveFader(EFader::Kelvin,.75f);
			EndFader(EFader::Kelvin);
			if(Settings().Zones[0].Kelvin!=6150 || Settings().Zones[5].Kelvin!=6500 || Settings().Zones[1].Kelvin!=4000)return false;
			Select(2,false);
			House->SetSettings(Saved);
			Quick->Write(EFader::Master,40);
			if(Settings().Zones!=Saved.Zones || !FMath::IsNearlyEqual(Settings().Output(0),.06f,.00001f))return false;
			Quick->Write(EFader::Level,75);
			Quick->Write(EFader::Kelvin,4100);
			for(int32 I=0;I<Settings().Zones.Num();++I)
				if(!FMath::IsNearlyEqual(Settings().Output(I),.3f,.00001f) || Settings().Zones[I].Kelvin!=4100)return false;
			House->SetSettings(Saved);
			return Map->GetChildren()->Num()==3;
		}
		void CheckDrag()
		{
			const auto Saved=Settings();
			// An unattended native tool window is not painted by the game's
			// offscreen viewport. Force its first layout and paint before using
			// the cached geometry for pointer positions and mouse capture.
			auto& Slate=FSlateApplication::Get();
			const auto Window=Slate.FindWidgetWindow(SharedThis(this));
			TArray<FColor> Pixels;
			FIntVector Size=FIntVector::ZeroValue;
			if(!Window || !Slate.TakeScreenshot(Window.ToSharedRef(),Pixels,Size) || Pixels.IsEmpty())
			{
				UE_LOG(LogTSAVPrevisRuntime,Error,TEXT("TSAV_HOUSE_FADERS_FAIL no console paint"));
				return;
			}
			auto DragToHalf=[this,&Slate](const TSharedPtr<SSlider>& Slider,bool bMixed=false)
			{
				// The console lives in a separate native window. Offscreen tests
				// cannot ask the OS for the window under the real mouse. Route the
				// pointer through its arranged Slate path, as in TestTear.
				FWidgetPath LayoutPath;
				if(!Slider || !Slate.GeneratePathToWidgetUnchecked(Slider.ToSharedRef(),LayoutPath))return false;
				TArray<FWidgetAndPointer> Hits;
				for(int32 I=0;I<LayoutPath.Widgets.Num();++I)Hits.Emplace(LayoutPath.Widgets[I]);
				const FWidgetPath Path{MakeArrayView(Hits)};
				const auto& G=LayoutPath.Widgets.Last().Geometry;
				if(G.GetLocalSize().X<32 || G.GetLocalSize().Y<=0)
				{
					UE_LOG(LogTSAVPrevisRuntime,Error,TEXT("TSAV_HOUSE_DRAG invalid slider size %.2f x %.2f"),G.GetLocalSize().X,G.GetLocalSize().Y);
					return false;
				}
				// FNullWindow reports fullscreen even for a small detached console.
				// Give Slate physical display pixels. It scales them into this window
				// before dispatching to SSlider, once for the press and once per move.
				auto DisplayPixel=[&](float Fraction) -> FVector2D
				{
					const FVector2D At=G.LocalToAbsolute(G.GetLocalSize()*FVector2D(Fraction,.5));
					const auto W=Path.GetWindow();
					if (GIsEditor || !Slate.GetTransformFullscreenMouseInput() || W->GetWindowMode()!=EWindowMode::Fullscreen) return At;
					FDisplayMetrics Metrics;
					Slate.GetCachedDisplayMetrics(Metrics);
					const FVector2D Display=Metrics.MonitorInfo.IsEmpty() ?
						FVector2D(Metrics.PrimaryDisplayWidth,Metrics.PrimaryDisplayHeight) : FVector2D(W->GetFullScreenInfo().GetSize2f());
					const FVector2D Origin=W->GetPositionInScreen();
					return Origin+(At-Origin)*Display/FVector2D(W->GetSizeInScreen());
				};
				const FVector2D Start=DisplayPixel(bMixed?.75f:.85f),End=DisplayPixel(.5f);
				TSet<FKey> Keys{EKeys::LeftMouseButton};
				const FModifierKeysState Mods;
				const uint32 Pointer=FSlateApplication::CursorPointerIndex;
				const bool Down=Slate.RoutePointerDownEvent(Path,FPointerEvent(Pointer,Start,Start,Keys,EKeys::LeftMouseButton,0,Mods)).IsEventHandled();
				const float AtPress=Slider==MasterSlider?Settings().Master:Settings().Zones[2].Level;
				const float Peer=Settings().Zones[0].Level;
				const bool Captured=Slider->HasMouseCapture();
				const bool Moved=Slate.RoutePointerMoveEvent(Path,FPointerEvent(Pointer,End,Start,Keys,EKeys::Invalid,0,Mods),false);
				Keys.Reset();
				const bool Up=Slate.RoutePointerUpEvent(Path,FPointerEvent(Pointer,End,End,Keys,EKeys::LeftMouseButton,0,Mods)).IsEventHandled();
				UE_LOG(LogTSAVPrevisRuntime,Display,TEXT("TSAV_HOUSE_DRAG down=%d captured=%d moved=%d up=%d released=%d width=%.2f x=%.2f..%.2f pressed=%.2f"),
					Down,Captured,Moved,Up,!Slider->HasMouseCapture(),G.GetLocalSize().X,Start.X,End.X,AtPress);
				const bool bValues=bMixed?(AtPress==1.f && Peer>.60f && Peer<1.f):(AtPress>.75f && AtPress<.95f);
				return Down && Captured && Moved && Up && !Slider->HasMouseCapture() && bValues;
			};
			const bool bMaster=DragToHalf(MasterSlider) && FMath::IsNearlyEqual(Settings().Master,.5f,.02f);
			const bool bZone=DragToHalf(LevelSlider) && FMath::IsNearlyEqual(Settings().Output(2),.25f,.02f) &&
				Settings().Zones[0]==Saved.Zones[0];
			Select(0,true);
			const bool bRelative=DragToHalf(LevelSlider,true) && FMath::IsNearlyEqual(Settings().Zones[0].Level,.15f,.02f)
				&& FMath::IsNearlyEqual(Settings().Zones[2].Level,.5f,.02f);
			Select(2,false);
			UE_LOG(LogTSAVPrevisRuntime,Display,TEXT("TSAV_HOUSE_FADERS_%s master=%d zone=%d levels=%.3f,%.3f output=%.3f mixed=%d"),
				bMaster && bZone && bRelative?TEXT("PASS"):TEXT("FAIL"),bMaster,bZone,Settings().Master,Settings().Zones[2].Level,Settings().Output(2),bRelative);
			House->SetSettings(Saved);
		}
#endif
	public:
		SLATE_BEGIN_ARGS(SHouseDesk) {} SLATE_END_ARGS()
		void Construct(const FArguments&,UTSAVHouseLights* InHouse,bool bInAllZones)
		{
			House=InHouse;
			House->RefreshRoom();
			bAllZones=bInAllZones;
			if(bAllZones)
			{
				ChildSlot[AllLights()];
				return;
			}
			ChildSlot[SNew(SScrollBox)+SScrollBox::Slot()
				[SNew(SVerticalBox)
					+SVerticalBox::Slot().AutoHeight().Padding(0,0,0,10)[Header()]
					+SVerticalBox::Slot().AutoHeight()
					[SNew(SHorizontalBox).Visibility_Lambda([this]{return Ready()?EVisibility::Visible:EVisibility::Collapsed;})
						+SHorizontalBox::Slot().FillWidth(6).Padding(0,0,10,0)[Plan()]
						+SHorizontalBox::Slot().FillWidth(4).MinWidth(286).MaxWidth(535)
						[SNew(SVerticalBox)
							+SVerticalBox::Slot().AutoHeight()[Master()]
							+SVerticalBox::Slot().AutoHeight().Padding(0,10)[Zones()]
							+SVerticalBox::Slot().AutoHeight()[Inspector()]]]]];
			RefreshMap();
#if !UE_BUILD_SHIPPING
			if(FApp::IsUnattended() && FParse::Param(FCommandLine::Get(),TEXT("TSAVHousePanel")))
			{
				if(CheckPanel())
				{
					UE_LOG(LogTSAVPrevisRuntime,Display,TEXT("TSAV_HOUSE_PANEL_PASS rows=3 columns=2 select=1 mixed=1 rename=1 allFixtures=1"));
					TSAVDragReview::AfterLayout([Weak=TWeakPtr<SHouseDesk>(SharedThis(this))]{if(auto Desk=Weak.Pin())Desk->CheckDrag();});
				}
				else {UE_LOG(LogTSAVPrevisRuntime,Error,TEXT("TSAV_HOUSE_PANEL_FAIL grid=%dx%d"),Grid.X,Grid.Y);}
			}
#endif
		}
		virtual void Tick(const FGeometry& Geometry,double Time,float Delta) override
		{
			SCompoundWidget::Tick(Geometry,Time,Delta);
			RefreshMap();
		}
	};

	TSharedRef<SWidget> Make(UWorld* World,bool bAllZones)
	{
		if(auto* House=World?World->GetSubsystem<UTSAVHouseLights>():nullptr)return SNew(SHouseDesk,House,bAllZones);
		return Label(TEXT("House lights unavailable."));
	}
}

