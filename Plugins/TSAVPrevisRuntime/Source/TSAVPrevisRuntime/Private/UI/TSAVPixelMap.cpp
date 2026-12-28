// Copyright TSAV. All Rights Reserved.
#include "UI/TSAVPixelMap.h"
#include "UI/TSAVPanelConnections.h"
#include "UI/TSAVCalculation.h"
#include "UI/TSAVDialogStyle.h"
#include "Engine/GameViewportClient.h"
#include "Engine/World.h"
#include "Framework/Application/SlateApplication.h"
#include "Styling/CoreStyle.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SCheckBox.h"
#include "Widgets/Input/SNumericEntryBox.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SScrollBox.h"
#include "Widgets/Layout/SScaleBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SCompoundWidget.h"
#include "Widgets/Text/STextBlock.h"
#if !UE_BUILD_SHIPPING
#include "ProceduralMeshComponent.h"
#endif

namespace TSAVPixelMap
{
	using namespace TSAVDialog;
	class SEditor final : public SCompoundWidget
	{
		TSharedPtr<FMap> Model;
		TWeakObjectPtr<UGameViewportClient> Viewport;
		TWeakPtr<SWidget> PreviousFocus;
		TFunction<void(const FTSAVBackdropSpec&)> Accepted;
		bool Closed=false;
		static const FSlateBrush* White(){return FCoreStyle::Get().GetBrush("WhiteBrush");}
		static FSlateFontInfo Font(int32 Pt,bool Bold=true){return FCoreStyle::GetDefaultFontStyle(Bold?TEXT("Bold"):TEXT("Regular"),Pt);}
		TSharedRef<STextBlock> Text(const FString& Value,int32 Pt=10,FLinearColor Ink=Label,bool Wrap=false) const
		{
			return SNew(STextBlock).Text(FText::FromString(Value)).ColorAndOpacity(Ink)
				.Font(Font(Pt,Pt>=11)).AutoWrapText(Wrap);
		}
		TSharedRef<SButton> Button(const FString& Name,TFunction<void()> Fn,bool Primary=false)
		{
			return SNew(SButton).ButtonStyle(ButtonStyle()).ButtonColorAndOpacity(Primary?Action:Surface)
				.HAlign(HAlign_Center).VAlign(VAlign_Center).ContentPadding(FMargin(9,7))
				.OnClicked_Lambda([Fn=MoveTemp(Fn)]{Fn();return FReply::Handled();})[Text(Name)];
		}
		TSharedRef<SWidget> Field(const TCHAR* Name,int32 Index)
		{
			return SNew(SVerticalBox)
			+ SVerticalBox::Slot().AutoHeight().Padding(0,0,0,3)[Text(Name,9,Muted)]
			+ SVerticalBox::Slot().AutoHeight()[SNew(SNumericEntryBox<int32>).EditableTextBoxStyle(TSAVDialog::NumericStyle()).AllowSpin(false)
				.TypeInterface(MakeShared<TSAVCalc::TInterface<int32>>()).MinValue(Index<2?1:0).MaxValue(1048576)
				.Font(Font(11)).IsEnabled_Lambda([this,Index]{return Index<2 || Model->Anchor!=INDEX_NONE;})
				.Value_Lambda([this,Index]()->TOptional<int32>{return Index<2 ? Model->Size[Index] : Model->Origin()[Index-2];})
				.OnValueCommitted_Lambda([this,Index](int32 V,ETextCommit::Type How){if (How!=ETextCommit::OnCleared) Model->Number(Index,V);})];
		}
		void Preset(int32 W,int32 H)
		{
			Model->Save(); Model->Size=FIntPoint(W,H); Model->bStretch=false; Model->FitView();
		}
		void Close(bool Apply)
		{
			if (Closed || (Apply && !Model->CanApply()) || !Viewport.IsValid()) return;
			Closed=true;
			auto Keep=SharedThis(this);
			Viewport->RemoveViewportWidgetContent(Keep);
			if (PreviousFocus.IsValid()) FSlateApplication::Get().SetKeyboardFocus(PreviousFocus.Pin());
			if (Apply && Accepted)
			{
				Model->Commit(Model->bStretch);
				Accepted(Model->Draft);
			}
		}
		TSharedRef<SWidget> Tool(bool Ports)
		{
			return SNew(SButton).ButtonStyle(ButtonStyle())
				.ButtonColorAndOpacity_Lambda([this,Ports]()->FSlateColor{return Model->bPorts==Ports?Action:Surface;})
				.ContentPadding(FMargin(16,9)).HAlign(HAlign_Center)
				.OnClicked_Lambda([this,Ports]{Model->bPorts=Ports;Model->Route.Notice.Reset();return FReply::Handled();})
				[SNew(STextBlock).Text(FText::FromString(Ports?TEXT("Port mapping"):TEXT("Select / move"))).Font(Font(11))
					.ColorAndOpacity_Lambda([this,Ports]()->FSlateColor{return Model->bPorts==Ports?Label:Muted;})];
		}
		TSharedRef<SWidget> PortStrip()
		{
			auto M=Model;
			auto Strip=SNew(SHorizontalBox);
			Strip->AddSlot().AutoWidth().VAlign(VAlign_Center).Padding(0,0,12,0)[Text(TEXT("OUTPUT"),10,Muted)];
			auto Prev=Button(TEXT("<"),[M]{M->Route.Port=FMath::Max(1,M->Route.Port-10);});
			auto Next=Button(TEXT(">"),[M]{M->Route.Port=FMath::Min(4096,M->Route.Port+10);});
			Prev->SetEnabled(TAttribute<bool>::CreateLambda([M]{return M->Route.Port>10;}));
			Next->SetEnabled(TAttribute<bool>::CreateLambda([M]{return M->Route.Port<4091;}));
			Strip->AddSlot().AutoWidth()[Prev];
			for (int32 I=1;I<=10;++I)
			{
				auto Index=[M,I]{return 10*((M->Route.Port-1)/10)+I;};
				Strip->AddSlot().FillWidth(1).Padding(3,0)
				[SNew(SButton).ButtonStyle(ButtonStyle()).ContentPadding(FMargin(2,5)).HAlign(HAlign_Center)
					.IsEnabled_Lambda([Index]{return Index()<=4096;})
					.ButtonColorAndOpacity_Lambda([M,Index]()->FSlateColor{return M->Route.Port==Index()?PortColor(Index()):Surface;})
					.OnClicked_Lambda([M,Index]{M->Route.Port=Index();M->Route.Notice.Reset();M->bPorts=true;return FReply::Handled();})
					[SNew(SVerticalBox)
						+SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Center)
							[SNew(STextBlock).Font(Font(11)).ColorAndOpacity(Label).Text_Lambda([Index]{
								return FText::FromString(Index()>4096?FString(TEXT("-")):FString::Printf(TEXT("P%d"),Index()));})]
						+SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Center)
							[SNew(STextBlock).Font(Font(9,false)).ColorAndOpacity_Lambda([M,Index]()->FSlateColor{
								return M->Route.Port==Index()?Label:Muted;}).Text_Lambda([M,Index]{
								const int32 N=M->Route.Count.FindRef(Index());
								return FText::FromString(N>0?FString::Printf(TEXT("%d / %d"),N,M->Route.Capacity()):FString(TEXT("-")));})]
					]];
			}
			Strip->AddSlot().AutoWidth()[Next];
			Strip->AddSlot().AutoWidth().Padding(14,0,4,0).VAlign(VAlign_Center)[Text(TEXT("Go to P"),10,Muted)];
			Strip->AddSlot().AutoWidth().VAlign(VAlign_Center)[SNew(SBox).WidthOverride(68)
				[SNew(SNumericEntryBox<int32>).EditableTextBoxStyle(NumericStyle()).Font(Font(11)).MinValue(1).MaxValue(4096)
					.Value_Lambda([M]()->TOptional<int32>{return M->Route.Port;})
					.OnValueCommitted_Lambda([M](int32 V,ETextCommit::Type How){
						if (How!=ETextCommit::OnCleared && V!=M->Route.Port)
						{M->Route.Port=FMath::Clamp(V,1,4096);M->Route.Notice.Reset();M->bPorts=true;}
					})]];
			return Strip;
		}
		TSharedRef<SWidget> SelectionControls()
		{
			auto M=Model;
			return SNew(SVerticalBox).Visibility_Lambda([M]{return M->bPorts?EVisibility::Collapsed:EVisibility::Visible;})
				+SVerticalBox::Slot().AutoHeight()[Text(TEXT("Input raster"),12)]
				+SVerticalBox::Slot().AutoHeight().Padding(0,6)
					[SNew(SHorizontalBox)
					+SHorizontalBox::Slot().FillWidth(1).Padding(0,0,6,0)[Field(TEXT("Width (px)"),0)]
					+SHorizontalBox::Slot().FillWidth(1)[Field(TEXT("Height (px)"),1)]]
				+SVerticalBox::Slot().AutoHeight()
					[SNew(SHorizontalBox)
					+SHorizontalBox::Slot().FillWidth(1)[Button(TEXT("720p"),[this]{Preset(1280,720);})]
					+SHorizontalBox::Slot().FillWidth(1).Padding(5,0)[Button(TEXT("1080p"),[this]{Preset(1920,1080);})]
					+SHorizontalBox::Slot().FillWidth(1)[Button(TEXT("UHD"),[this]{Preset(3840,2160);})]]
				+SVerticalBox::Slot().AutoHeight().Padding(0,15,0,0)[Text(TEXT("Selection origin"),12)]
				+SVerticalBox::Slot().AutoHeight().Padding(0,6,0,9)
					[SNew(SHorizontalBox)
					+SHorizontalBox::Slot().FillWidth(1).Padding(0,0,6,0)[Field(TEXT("X from left (px)"),2)]
					+SHorizontalBox::Slot().FillWidth(1)[Field(TEXT("Y from top (px)"),3)]]
				+SVerticalBox::Slot().AutoHeight()[Button(TEXT("Reset to regular grid"),[M]{M->Reset(false);})]
				+SVerticalBox::Slot().AutoHeight().Padding(0,4)[Button(TEXT("Match input to wall pixels"),[M]{M->Reset(true);})]
				+SVerticalBox::Slot().AutoHeight().Padding(0,5)[SNew(SCheckBox)
					.IsChecked_Lambda([M]{return M->bStretch?ECheckBoxState::Checked:ECheckBoxState::Unchecked;})
					.OnCheckStateChanged_Lambda([M](ECheckBoxState State){M->Save();M->bStretch=State==ECheckBoxState::Checked;})
					[Text(TEXT("Stretch full input"))]]
				+SVerticalBox::Slot().AutoHeight()[Text(TEXT("Moving cabinets switches to pixel mapping. Overlapping panels repeat source pixels."),9,Muted,true)];
		}
		TSharedRef<SWidget> WiringControls()
		{
			auto M=Model;
			return SNew(SVerticalBox).Visibility_Lambda([M]{return M->bPorts?EVisibility::Visible:EVisibility::Collapsed;})
				+SVerticalBox::Slot().AutoHeight()[SNew(STextBlock).Font(Font(12)).ColorAndOpacity(Label)
					.Text_Lambda([M]{const auto& R=M->Route;return FText::FromString(FString::Printf(TEXT("Port %d    /    %d of %d panels"),R.Port,R.Count.FindRef(R.Port),R.Capacity()));})]
				+SVerticalBox::Slot().AutoHeight().Padding(0,6)[SNew(STextBlock).Font(Font(10)).ColorAndOpacity(Accent)
					.Text_Lambda([M]{const auto& R=M->Route;return FText::FromString(FString::Printf(TEXT("%lld / %d pixels"),R.Pixels*R.Count.FindRef(R.Port),R.Processor->PixelsPerPort));})]
				+SVerticalBox::Slot().AutoHeight().Padding(0,2,0,8)[SNew(STextBlock).Font(Font(10,false)).ColorAndOpacity(Muted)
					.AutoWrapText(true).Text_Lambda([M]{const auto& R=M->Route;return FText::FromString(FString::Printf(TEXT("%s preview   /   Unit %d, output %d"),R.Processor->Model,1+(R.Port-1)/R.Processor->Ports,1+(R.Port-1)%R.Processor->Ports));})]
				+SVerticalBox::Slot().AutoHeight()
					[SNew(SHorizontalBox)
					+SHorizontalBox::Slot().FillWidth(1).Padding(0,0,6,0)[Button(TEXT("Clear port"),[M]{M->Rewire(true,false,false);})]
					+SHorizontalBox::Slot().FillWidth(1)[Button(TEXT("Reset to auto"),[M]{M->Rewire(true,true,false);})]]
				+SVerticalBox::Slot().AutoHeight().Padding(0,16,0,5)[Text(TEXT("Snake entire wall"),12)]
				+SVerticalBox::Slot().AutoHeight().Padding(0,0,0,7)[Text(TEXT("Replace all data paths starting at the selected port. Choose the first direction."),10,Muted,true)]
				+SVerticalBox::Slot().AutoHeight()
					[SNew(SHorizontalBox)
					+SHorizontalBox::Slot().FillWidth(1).Padding(0,0,6,0)[Button(TEXT("Rows right"),[M]{M->Rewire(false,false,false);})]
					+SHorizontalBox::Slot().FillWidth(1)[Button(TEXT("Rows left"),[M]{M->Rewire(false,false,true);})]]
				+SVerticalBox::Slot().AutoHeight().Padding(0,5,0,10)
					[SNew(SHorizontalBox)
					+SHorizontalBox::Slot().FillWidth(1).Padding(0,0,6,0)[Button(TEXT("Columns down"),[M]{M->Rewire(false,true,false);})]
					+SHorizontalBox::Slot().FillWidth(1)[Button(TEXT("Columns up"),[M]{M->Rewire(false,true,true);})]]
				+SVerticalBox::Slot().AutoHeight()[Text(TEXT("Numbers continue across processors. Confirm the actual model and regenerate existing runs in Cable paths. Power wiring stays separate."),9,Muted,true)];
		}
		TSharedRef<SWidget> WallView()
		{
			auto M=Model;
			return SNew(SBorder).BorderImage(White()).BorderBackgroundColor(Panel).Padding(13)
				[SNew(SVerticalBox)
					+SVerticalBox::Slot().AutoHeight()
					[SNew(SHorizontalBox)
						+SHorizontalBox::Slot().FillWidth(1)[Text(TEXT("Audience view"),12)]
						+SHorizontalBox::Slot().AutoWidth()[Text(FString::Printf(TEXT("%d x %d"),M->Draft.Columns,M->Draft.Rows),11,Muted)]]
					+SVerticalBox::Slot().FillHeight(.38f)[LayoutView(M,true)]
					+SVerticalBox::Slot().AutoHeight().Padding(0,2,0,8)[Text(TEXT("Fixed panel positions, including overlaps on the canvas."),9,Muted,true)]
					+SVerticalBox::Slot().AutoHeight().Padding(0,2,0,11)[SNew(SBox).HeightOverride(1)[SNew(SBorder).BorderImage(White()).BorderBackgroundColor(EdgeColor)]]
					+SVerticalBox::Slot().FillHeight(.62f)[SNew(SScrollBox)
						+SScrollBox::Slot()[SelectionControls()]
						+SScrollBox::Slot()[WiringControls()]]];
		}
		TSharedRef<SWidget> Canvas()
		{
			auto M=Model;
			return SNew(SBorder).BorderImage(White()).BorderBackgroundColor(Panel).Padding(13)
			[SNew(SVerticalBox)
				+SVerticalBox::Slot().AutoHeight()[SNew(SHorizontalBox)
					+SHorizontalBox::Slot().FillWidth(1).VAlign(VAlign_Center)
					[SNew(STextBlock).Font(Font(12)).ColorAndOpacity(Label).Text_Lambda([M]{
						return FText::FromString(FString::Printf(TEXT("Processor canvas    /    %d x %d px"),M->Size.X,M->Size.Y));})]
					+SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(4,0,10,0)[SNew(SCheckBox)
						.Visibility_Lambda([M]{return M->bPorts?EVisibility::Collapsed:EVisibility::Visible;})
						.IsChecked_Lambda([M]{return M->bSnap?ECheckBoxState::Checked:ECheckBoxState::Unchecked;})
						.OnCheckStateChanged_Lambda([M](ECheckBoxState State){M->bSnap=State==ECheckBoxState::Checked;})
						[Text(TEXT("Snap by cabinet"))]]
					+SHorizontalBox::Slot().AutoWidth().Padding(0,0,5,0)[Button(TEXT("Select all"),[M]{M->bPorts=false;M->All();})]
					+SHorizontalBox::Slot().AutoWidth()[Button(TEXT("Fit view"),[M]{M->FitView();})]]
				+SVerticalBox::Slot().AutoHeight().Padding(0,7,0,4)[SNew(STextBlock).Font(Font(10,false)).ColorAndOpacity(Muted).AutoWrapText(true)
					.Text_Lambda([M]{return FText::FromString(M->bPorts?
						TEXT("Drag in cable order. Right-drag to release. Gray is automatic. The gold square marks the first panel."):
						TEXT("Drag from empty space or an unselected panel to box a group. Drag a selected panel to move it. Ctrl toggles. Shift selects a range."));})]
				+SVerticalBox::Slot().FillHeight(1)[LayoutView(M)]
				+SVerticalBox::Slot().AutoHeight().Padding(0,4,0,0)[SNew(STextBlock).Font(Font(10,false)).ColorAndOpacity(Muted).AutoWrapText(true)
					.Text_Lambda([M]{
						const int I=M->Hover;
						if (!M->Points.IsValidIndex(I)) return FText::FromString(FString::Printf(TEXT("Wheel to zoom   /   Middle-drag to pan   /   %d%% of fit     /     %s"),
							int32(FMath::RoundToInt(M->Zoom*100.)),M->bPorts?TEXT("Port . sequence"):TEXT("P = manual    A = automatic")));
						const auto Pin=M->Route.Display[I];
						const int32 W=M->Draft.Columns;
						return FText::FromString(FString::Printf(TEXT("Row %d   Col %d     /     X %d   Y %d px     /     P%d   Position %d    (%s)"),
							I/W+1,(M->Draft.bAudienceOrder?I%W:W-1-I%W)+1,M->Points[I].X,M->Points[I].Y,Pin.X,Pin.Y,M->Manual(I)?TEXT("manual"):TEXT("auto")));
					})]];
		}
		FText Summary() const
		{
			const auto& M=*Model;
			if (!M.Route.Notice.IsEmpty()) return FText::FromString(M.Route.Notice);
			if (!M.Route.Error.IsEmpty()) return FText::FromString(M.Route.Error);
			if (!M.bStretch && M.Invalid()) return FText::FromString(FString::Printf(
				TEXT("%d outside input. Select the red panels in Audience view, then set X and Y or drag them back."),M.Invalid()));
			int32 Picked=0,Manual=0;
			for (int32 I:M.Route.Active) {if (M.Selected[I]) ++Picked; if (M.Manual(I)) ++Manual;}
			return FText::FromString(FString::Printf(TEXT("%d selected    /    %d manual    /    %d automatic    /    %d outputs    /    %s"),
				Picked,Manual,M.Route.Active.Num()-Manual,M.Route.Count.Num(),M.bStretch?TEXT("Stretch full input"):TEXT("Pixel mapped")));
		}
	public:
		SLATE_BEGIN_ARGS(SEditor) {} SLATE_END_ARGS()
		void Construct(const FArguments&,UGameViewportClient* View,TSharedPtr<FMap> InModel,
			TFunction<void(const FTSAVBackdropSpec&)> OnApply,FString Screen)
		{
			PreviousFocus=FSlateApplication::Get().GetKeyboardFocusedWidget();
			Model=MoveTemp(InModel);
			Viewport=View;
			Accepted=MoveTemp(OnApply);
			auto M=Model;
			auto Apply=Button(TEXT("Apply"),[this]{Close(true);},true);
			Apply->SetEnabled(TAttribute<bool>::CreateLambda([M]{return M->CanApply();}));
			auto Undo=Button(TEXT("Undo"),[M]{M->Undo();});
			Undo->SetEnabled(TAttribute<bool>::CreateLambda([M]{return !M->History.IsEmpty();}));
			ChildSlot[SNew(SBorder).BorderImage(White()).BorderBackgroundColor(Chrome).Padding(15)
				[SNew(SVerticalBox)
					+SVerticalBox::Slot().AutoHeight().Padding(0,0,0,12)
					[SNew(SHorizontalBox)
						+SHorizontalBox::Slot().FillWidth(1).VAlign(VAlign_Center)
						[SNew(SVerticalBox)
							+SVerticalBox::Slot().AutoHeight()[Text(TEXT("Pixel map + ports"),18)]
							+SVerticalBox::Slot().AutoHeight().Padding(0,2,0,0)[Text(FString::Printf(TEXT("%s    /    %d active panels    /    %d x %d px each"),*Screen,M->Route.Active.Num(),M->Pixels.X,M->Pixels.Y),10,Accent,true)]]
						+SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0,0,5,0)[Tool(false)]
						+SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)[Tool(true)]]
					+SVerticalBox::Slot().AutoHeight().Padding(0,0,0,12)[PortStrip()]
					+SVerticalBox::Slot().FillHeight(1)
					[SNew(SHorizontalBox)
						+SHorizontalBox::Slot().FillWidth(1).Padding(0,0,12,0)[Canvas()]
						+SHorizontalBox::Slot().AutoWidth()[SNew(SBox).WidthOverride(316)[WallView()]]]
					+SVerticalBox::Slot().AutoHeight().Padding(0,12,0,0)
					[SNew(SHorizontalBox)
						+SHorizontalBox::Slot().FillWidth(1).Padding(0,0,9,0).VAlign(VAlign_Center)
						[SNew(STextBlock).Text_Lambda([this]{return Summary();}).Font(Font(10))
							.ColorAndOpacity_Lambda([M]()->FSlateColor{return M->Route.Notice.IsEmpty() && M->Route.Error.IsEmpty() && M->CanApply()?Muted:WarmAccent;}).AutoWrapText(true)]
						+SHorizontalBox::Slot().AutoWidth()[Undo]
						+SHorizontalBox::Slot().AutoWidth().Padding(9,0)[Button(TEXT("Cancel"),[this]{Close(false);})]
						+SHorizontalBox::Slot().AutoWidth()[SNew(SBox).WidthOverride(116)[Apply]]]
				]];
		}
		virtual bool SupportsKeyboardFocus() const override { return true; }
		virtual FReply OnMouseButtonDown(const FGeometry&,const FPointerEvent&) override { return FReply::Handled(); }
		virtual FReply OnKeyDown(const FGeometry&,const FKeyEvent& E) override
		{
			if (E.GetKey()==EKeys::Escape) Close(false);
			else if (E.IsControlDown() && E.GetKey()==EKeys::Z) Model->Undo();
			else if (E.IsControlDown() && E.GetKey()==EKeys::A) {Model->bPorts=false; Model->All();}
			return FReply::Handled();
		}
	};

	static void Display(UGameViewportClient* View,TSharedPtr<FMap> M,TFunction<void(const FTSAVBackdropSpec&)> OnApply,const FString& Screen)
	{
		auto Editor=SNew(SEditor,View,MoveTemp(M),MoveTemp(OnApply),Screen);
		View->AddViewportWidgetContent(Editor,415);
		FSlateApplication::Get().SetKeyboardFocus(Editor);
	}
}

void FTSAVPixelMap::Open(UWorld* World,const FTSAVBackdropSpec& Initial,TFunction<void(const FTSAVBackdropSpec&)> OnApply,const FString& Screen)
{
	auto* View=World?World->GetGameViewport():nullptr;
	if (!View || Initial.Columns<1 || Initial.Rows<1 || Initial.Columns>64 || Initial.Rows>64 ||
		Initial.PanelResolutionX<1 || Initial.PanelResolutionY<1 || Initial.PanelResolutionX>8192 || Initial.PanelResolutionY>8192) return;
	TSAVPixelMap::Display(View,MakeShared<TSAVPixelMap::FMap>(Initial),MoveTemp(OnApply),Screen);
}

TSharedRef<SWidget> FTSAVPixelMap::Preview(const FTSAVBackdropSpec& Initial)
{
	return TSAVPixelMap::LayoutView(MakeShared<TSAVPixelMap::FMap>(Initial),false,true);
}

#if !UE_BUILD_SHIPPING
bool FTSAVPixelMap::ReviewEditor(UWorld* World,const FTSAVBackdropSpec& Initial,bool Ports)
{
	auto* View=World?World->GetGameViewport():nullptr;
	auto M=MakeShared<TSAVPixelMap::FMap>(Initial);
	if (!View || !TSAVPixelMap::ReviewGestures(*M)) return false;
	M->bPorts=Ports;
	TSAVPixelMap::Display(View,M,[](const FTSAVBackdropSpec&){},TEXT("Left LED wall"));
	return true;
}

bool FTSAVPixelMap::Review(ATSAVLEDWall& Wall)
{
	// The configurator test supplies an 8x4 side wall with cabinet 0 blanked.
	const FString Original=Wall.CaptureTSAVState();
	FTSAVBackdropSpec Input;
	Input.ReadFrom(Wall);
	if (Input.Columns!=8 || Input.Rows!=4 || Input.PanelResolutionX!=128 || Input.PanelResolutionY!=128 ||
		!Input.PanelEdgeStyles.IsValidIndex(0) || Input.PanelEdgeStyles[0]!=ETSAVLEDPanelEdgeStyle::Disabled) return false;
	TSAVPixelMap::FMap Map(Input);
	Map.All();
	Map.Number(0,1920);
	Map.Number(1,1080);
	Map.Number(2,96);
	Map.Number(3,72);
	// A disabled cell is excluded from both moves and source bounds checking.
	if (Map.Points[0]!=Map.Regular(0)) return false;
	Map.Points[0]=FIntPoint(3000,2000);
	Map.Select(1,false,false);
	Map.Number(2,1347);
	Map.Number(3,222);
	Map.Number(2,1920);
	if (Map.Invalid()!=1) return false;
	Map.Undo();
	if (Map.Invalid()) return false;
	Map.Commit(false);
	auto Result=Map.Draft;
	Result.CabinetDataLinks.Init(FIntPoint::ZeroValue,32);
	Result.CabinetDataLinks[1]=FIntPoint(2,1);
	Result.ApplyTo(Wall);
	const FString Mapped=Wall.CaptureTSAVState();
	if (!Wall.RestoreTSAVState(Original) || !Wall.CabinetPixelOffsets.IsEmpty() || !Wall.CabinetDataLinks.IsEmpty() ||
		!Wall.RestoreTSAVState(Mapped) || !Wall.IsCanvasMappingValid() || Wall.PanelLinks.Num()!=31 ||
		Wall.PanelLinks[0].GridPosition!=FIntPoint(1,0) ||
		Wall.PanelLinks[0].CanvasPixelPosition!=FIntPoint(1347,222) || Wall.CabinetDataLinks!=Result.CabinetDataLinks ||
		Wall.CabinetPixelOffsets!=Result.CabinetPixelOffsets) return false;
	auto* Mesh=Wall.FindComponentByClass<UProceduralMeshComponent>();
	const auto* Section=Mesh?Mesh->GetProcMeshSection(0):nullptr;
	if (!Section || Section->ProcVertexBuffer.Num()<4) return false;
	FBox2D UV(ForceInit);
	for (int32 I=0; I<4; ++I) UV+=FVector2D(Section->ProcVertexBuffer[I].UV0);
	const FVector2D Resolution(Wall.GetWallResolutionPixels());
	if (!(UV.Min*Resolution+FVector2D(Wall.CanvasPosition)).Equals(FVector2D(1347,222),.01) ||
		!(UV.GetSize()*Resolution).Equals(FVector2D(128,128),.01)) return false;
	// The legacy full-input mode must ignore any stored custom map, including
	// coordinates outside the native raster. Switching it back restores the edit.
	Wall.bUseCanvasMapping=false;
	Wall.RebuildPanelLayout();
	Section=Mesh->GetProcMeshSection(0);
	if (!Section || Section->ProcVertexBuffer.Num()<4 || !Wall.IsCanvasMappingValid()) return false;
	FBox2D FitUV(ForceInit);
	for (int32 I=0; I<4; ++I) FitUV+=FVector2D(Section->ProcVertexBuffer[I].UV0);
	if (!(FitUV.Min*Resolution).Equals(FVector2D(768,0),.01)) return false;
	Result.Resize(9,5);
	return Result.CabinetPixelOffsets.Num()==45 && Result.CabinetPixelOffsets[10]==Map.Draft.CabinetPixelOffsets[9] &&
		Result.CabinetDataLinks[1]==FIntPoint(2,1) && Result.CabinetDataLinks.Last()==FIntPoint::ZeroValue &&
		Wall.RestoreTSAVState(Original);
}
#endif
