// Copyright TSAV. All Rights Reserved.
#include "UI/TSAVEventWidget.h"
#include "UI/TSAVMainWidget.h"
#include "UI/TSAVMenuButton.h"
#include "Project/TSAVOpening66.h"
#include "Blueprint/WidgetBlueprintLibrary.h"
#include "UI/TSAVFirstEvent66.h"
#include "UI/TSAVSeatingTool.h"
#include "UI/TSAVMathField.h"
#include "UI/TSAVCalculation.h"
#include "Video/TSAVConfidenceMonitor.h"
#include "UI/TSAVLEDWallConfiguratorWidget.h"
#include "UI/TSAVPixelMap.h"
#include "Containers/Ticker.h"
#include "TSAVDialogStyle.h"
#include "TSAVWindowButtons.h"
#include "TSAVDragReview.h"
#include "Core/TSAVUnits.h"
#include "TSAVPrevisRuntime.h"
#include "Widgets/Input/SNumericEntryBox.h"
#include "Audio/TSAVAudio.h"
#include "Framework/Application/SlateApplication.h"
#include "Misc/CommandLine.h"
#include "Misc/App.h"
#include "Misc/Parse.h"
#include "Widgets/Input/SComboButton.h"
#include "Widgets/Input/SSearchBox.h"
#include "Widgets/Views/SListView.h"
#include "Widgets/Layout/SWidgetSwitcher.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "Interaction/TSAVPlayerController.h"
#include "Project/TSAVProjectSubsystem.h"
#include "Project/TSAVPlanningSubsystem.h"
#include "Scene/TSAVEventBuilder.h"
#include "UI/TSAVF34Widget.h"
#include "UI/TSAVStageWidget.h"
#include "UI/TSAVFOHWidget.h"
#include "Drape/TSAVDrapeWidget.h"
#include "Imports/TSAVModelWidget.h"
#include "Widgets/Layout/SScaleBox.h"
#include "UI/TSAVProjectBrowserWidget.h"
#include "Rendering/DrawElements.h"
#include "Styling/CoreStyle.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SOverlay.h"
#include "Widgets/SLeafWidget.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SCheckBox.h"
#include "Widgets/Input/SEditableTextBox.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SScrollBox.h"
#include "Widgets/Text/STextBlock.h"

namespace TSAVWelcome
{
	const FLinearColor Ink(.011f,.021f,.038f);
	const FLinearColor Card(.026f,.045f,.074f);
	const FLinearColor Turquoise(.12f,.86f,.74f);
	const FLinearColor Muted(.55f,.68f,.79f);
	const TCHAR* Pages[] = {TEXT("Room"),TEXT("Audio"),TEXT("Video"),TEXT("Lighting"),TEXT("FOH"),TEXT("Stage"),TEXT("Truss"),TEXT("Models"),TEXT("Drape"),TEXT("LED backdrop")};
	const TCHAR* Names[] = {TEXT("Conference"), TEXT("Concert"), TEXT("Worship"), TEXT("Banquet")};
	const FSlateBrush* Fill() { return FCoreStyle::Get().GetBrush("WhiteBrush"); }
	FSlateFontInfo Font(int32 Size, bool Bold = false) { return FCoreStyle::GetDefaultFontStyle(Bold ? "Bold" : "Regular", Size); }
	TSharedRef<STextBlock> Label(const FString& Value, int32 Size=12, FLinearColor Color=Muted, bool Bold=false)
	{
		return SNew(STextBlock).Text(FText::FromString(Value)).Font(Font(Size,Bold)).ColorAndOpacity(Color).AutoWrapText(true);
	}

	// Native panel map and independent plan section, kept readable even in large rooms.
	class SBackdropPreview final : public SLeafWidget
	{
	public:
		SLATE_BEGIN_ARGS(SBackdropPreview) {} SLATE_END_ARGS()
		void Construct(const FArguments&) {}
		FTSAVBackdropSpec Draft;
		TArray<FVector2D> Path;
		virtual FVector2D ComputeDesiredSize(float) const override {return FVector2D(260,168);}
		virtual int32 OnPaint(const FPaintArgs&, const FGeometry& G, const FSlateRect&,
			FSlateWindowElementList& Out,int32 Layer,const FWidgetStyle&,bool) const override
		{
			if (Path.Num()<2) return Layer;
			const float W=G.GetLocalSize().X;
			auto Box=[&](float X,float Y,float Width,float H,FLinearColor Color)
			{
				FSlateDrawElement::MakeBox(Out,++Layer,G.ToPaintGeometry(FVector2f(Width,H),
					FSlateLayoutTransform(FVector2f(X,Y))),Fill(),ESlateDrawEffect::None,Color);
			};
			auto Text=[&](float X,float Y,const FString& S)
			{
				FSlateDrawElement::MakeText(Out,++Layer,G.ToPaintGeometry(FVector2f(W,18),FSlateLayoutTransform(FVector2f(X,Y))),
					S,Font(9,true),ESlateDrawEffect::None,Muted);
			};
			const auto& B=Draft;
			const float Scale=FMath::Min((W-24)/(B.Columns*B.PanelWidthCm),78.f/(B.Rows*B.PanelHeightCm));
			const float DX=Scale*B.PanelWidthCm,DY=Scale*B.PanelHeightCm;
			Box(0,0,W,160,Ink);
			Text(9,5,FString::Printf(TEXT("PIXEL MAP     %d x %d px"),B.Resolution().X,B.Resolution().Y));
			const float Gap=FMath::Min3(1.4f,DX*.18f,DY*.18f);
			for(int32 I=0;I<B.Columns*B.Rows;++I)
			{
				const auto Style=B.PanelEdgeStyles.IsValidIndex(I) ? B.PanelEdgeStyles[I] : ETSAVLEDPanelEdgeStyle::Square;
				if (Style==ETSAVLEDPanelEdgeStyle::Disabled) continue;
				Box((W-DX*B.Columns)*.5f+DX*(I%B.Columns),62.f-DY*B.Rows*.5f+DY*(I/B.Columns),DX-Gap,DY-Gap,
					B.PanelBends.IsValidIndex(I) && B.PanelBends[I].bEnabled ? FLinearColor(1.f,.48f,.07f) :
					Style==ETSAVLEDPanelEdgeStyle::Square ? FLinearColor(.06f,.41f,.67f) : Turquoise);
			}
			Text(9,104,TEXT("TOP VIEW     Audience below"));
			FBox2D Span(ForceInit);
			for (const auto& P:Path) Span+=P;
			const double Zoom=FMath::Min((W-28.)/FMath::Max(1.,Span.GetSize().Y),27./FMath::Max(1.,Span.GetSize().X));
			TArray<FVector2f> Line;
			for(const auto& P:Path)
				Line.Emplace(W*.5+(P.Y-Span.GetCenter().Y)*Zoom,138.-(P.X-Span.GetCenter().X)*Zoom);
			FSlateDrawElement::MakeLines(Out,++Layer,G.ToPaintGeometry(),Line,ESlateDrawEffect::None,FLinearColor(1,.51f,.09f),true,3);
			return Layer;
		}
	};

	// A schematic, scaled to the calculated room and stage. Audience symbols show the arrangement.
	enum class EPin { Light, Camera, Confidence };
	class SPlan final : public SLeafWidget
	{
	public:
		SLATE_BEGIN_ARGS(SPlan) {} SLATE_END_ARGS()
		void Construct(const FArguments&) { SetClipping(EWidgetClipping::ClipToBounds); }
		FTSAVEventLayout Layout;
		FTSAVEventOptions Options;
		TArray<FTSAVStagePlan::FRun> Stairs;
		TArray<FTSAVStagePlan::FRun> FOHStairs;
		void Bind(FTSAVEventOptions& InDraft,TFunction<void()> InChanged)
		{
			Draft=&InDraft;
			Changed=MoveTemp(InChanged);
			if (!ValidPoint(Selected)) Selected=INDEX_NONE;
			if (!ValidPoint(Hover,HoverPin)) Hover=INDEX_NONE;
			Problem.Reset();
		}
		void AttachHost(TSharedPtr<SBox> InHost) { Host=InHost; }
		FString Hint(EPin Pin=EPin::Light) const
		{
			if (!Problem.IsEmpty() && Pin==ActivePin) return Problem;
			if (Pin==EPin::Confidence)
			{
				if (!Layout.ConfidenceConflicts.IsEmpty()) return Layout.ConfidenceConflicts.CreateConstIterator().Value();
				return TEXT("Drag the gold monitors below the stage. After building, use Video switcher / Inputs for notes or a direct feed.");
			}
			if (Pin==EPin::Camera)
			{
				if (const FString* Issue=Layout.CameraConflicts.Find(Selected)) return *Issue;
				if (!Layout.CameraError.IsEmpty()) return Layout.CameraError;
				return FString::Printf(TEXT("%d / 12 feeds. Open the map for tripods, PTZ poles, risers and operator decks."),Options.Video.FeedCount());
			}
			if (Draft && ManualCount()<Draft->Rig.UplightMoves.Num())
				return TEXT("Layout changed. Unavailable positions use automatic spacing. Reset all clears the saved positions.");
			return FString::Printf(TEXT("Drag to snap %s from a wall or drape. Shift-drag to move freely. Right-click to reset."),
				*Setback(FTSAVUplightPoint::SetbackCm));
		}
		TSharedPtr<SPlan> OpenMap(EPin Pin=EPin::Light)
		{
			const auto Panel=Host.Pin();
			if (!Panel || !Draft || !PointCount(Pin)) return nullptr;
			const bool bForCamera=Pin==EPin::Camera, bMonitor=Pin==EPin::Confidence;
			const auto Big=SNew(SPlan);
			Big->bExpanded=true;
			Big->Preview=SharedThis(this);
			Big->Draft=Draft;
			Big->Host=Panel;
			Big->ActivePin=Pin;
			Big->bFrameStage=bMonitor;
			Big->Initial=Big->Moves();
			if (bForCamera) Big->InitialVideo=Draft->Video;
			Big->CopyPlan(*this);
			Big->Selected=ActivePin==Pin && ValidPoint(Selected) ? Selected : 0;
			if (bForCamera && !Layout.CameraConflicts.IsEmpty())
				Big->Selected=Layout.CameraConflicts.CreateConstIterator().Key();
			if (bMonitor && !Layout.ConfidenceConflicts.IsEmpty())
				Big->Selected=Layout.ConfidenceConflicts.CreateConstIterator().Key();
			auto Button=[Big](const TCHAR* Title,TFunction<void()> Click,bool bPrimary=false)
			{
				return SNew(SButton).ButtonStyle(TSAVDialog::ButtonStyle()).ContentPadding(FMargin(11,9))
					.HAlign(HAlign_Center).ButtonColorAndOpacity(bPrimary ? Turquoise : FLinearColor(.078f,.136f,.193f))
					.OnClicked_Lambda([Big,Click]{
						FSlateApplication::Get().SetKeyboardFocus(Big);
						Click();
						return FReply::Handled();
					})[Label(Title,11,bPrimary ? Ink : FLinearColor::White,true)];
			};
			auto Choice=[Big](const TCHAR* Title,int32 Value,bool bStair=false)
			{
				return SNew(SButton).ButtonStyle(TSAVDialog::ButtonStyle()).ContentPadding(FMargin(6,7)).HAlign(HAlign_Center)
					.ButtonColorAndOpacity_Lambda([Big,Value,bStair]()->FSlateColor{
						const auto& V=Big->Draft->Video;
						const int32 Current=bStair ? V.OperatorStairs.FindRef(Big->Selected) : V.PTZHeads.FindRef(Big->Selected);
						return (bStair ? Current==Value : (Current>0)==(Value>0)) ?
							FLinearColor(.025f,.32f,.34f) : FLinearColor(.078f,.136f,.193f);
					}).OnClicked_Lambda([Big,Value,bStair]{
						if (bStair) Big->SetOperator(Value);
						else if (!Value || !Big->Heads()) Big->SetHeads(Value);
						FSlateApplication::Get().SetKeyboardFocus(Big);
						return FReply::Handled();
					})[Label(Title,11,FLinearColor::White,true)];
			};
			Panel->SetContent(SNew(SBorder).BorderImage(Fill()).BorderBackgroundColor(Ink).Padding(26)
				[SNew(SVerticalBox)
				+SVerticalBox::Slot().AutoHeight().Padding(0,0,0,18)[SNew(SHorizontalBox)
					+SHorizontalBox::Slot().FillWidth(1)[Label(bMonitor ? TEXT("Confidence monitors") : bForCamera ? TEXT("Camera positions") : TEXT("Perimeter uplights"),22,FLinearColor::White,true)]
					+SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0,0,20,0)
						[Label(TEXT("STAGE AT TOP    /    STAGE RIGHT ON LEFT"),10,Muted,true)]
					+SHorizontalBox::Slot().AutoWidth()[Button(TEXT("Fit room"),[Big]{Big->Fit();})]]
				+SVerticalBox::Slot().FillHeight(1)[SNew(SHorizontalBox)
					+SHorizontalBox::Slot().FillWidth(1)[SNew(SBorder).BorderImage(Fill()).BorderBackgroundColor(Card).Padding(0)[Big]]
					+SHorizontalBox::Slot().AutoWidth().Padding(14,0,0,0)[SNew(SBox).WidthOverride(bForCamera ? 310 : 280)
						[SNew(SBorder).BorderImage(Fill()).BorderBackgroundColor(Card).Padding(18)
						[SNew(SVerticalBox)
						+SVerticalBox::Slot().FillHeight(1)[SNew(SScrollBox)+SScrollBox::Slot()[SNew(SVerticalBox)
						+SVerticalBox::Slot().AutoHeight()[Label(bMonitor ? TEXT("SELECTED MONITOR") : bForCamera ? TEXT("CAMERA POSITION") : TEXT("SELECTED LIGHT"),10,Turquoise,true)]
						+SVerticalBox::Slot().AutoHeight().Padding(0,6,0,12)[SNew(STextBlock).Font(Font(16,true)).ColorAndOpacity(FLinearColor::White)
							.Text_Lambda([Big]{return FText::FromString(FString::Printf(TEXT("%s %02d  /  %d"),Big->ActivePin==EPin::Confidence ? TEXT("Monitor") : Big->ActivePin==EPin::Camera ? TEXT("Position") : TEXT("Uplight"),Big->Selected+1,Big->PointCount(Big->ActivePin)));})]
						+SVerticalBox::Slot().AutoHeight()[SNew(SHorizontalBox)
							+SHorizontalBox::Slot().FillWidth(1).Padding(0,0,4,0)[Button(TEXT("Previous"),[Big]{Big->Step(-1);})]
							+SHorizontalBox::Slot().FillWidth(1).Padding(4,0,0,0)[Button(TEXT("Next"),[Big]{Big->Step(1);})]]
						+SVerticalBox::Slot().AutoHeight().Padding(0,10,0,10)[SNew(STextBlock).Font(Font(11)).ColorAndOpacity(FLinearColor::White)
							.Text_Lambda([Big]{return FText::FromString(Big->Readout());})]
						+SVerticalBox::Slot().AutoHeight().Padding(0,0,0,9)
							[SNew(SVerticalBox).Visibility(bForCamera ? EVisibility::Visible : EVisibility::Collapsed)
							+SVerticalBox::Slot().AutoHeight().Padding(0,0,0,5)[SNew(STextBlock).Font(Font(10,true)).ColorAndOpacity(Turquoise)
								.Text_Lambda([Big]{return FText::FromString(FString::Printf(TEXT("SUPPORT      /      %d OF 12 FEEDS"),Big->Draft->Video.FeedCount()));})]
							+SVerticalBox::Slot().AutoHeight()[SNew(SHorizontalBox)
								+SHorizontalBox::Slot().FillWidth(1).Padding(0,0,3,0)[Choice(TEXT("Tripod"),0)]
								+SHorizontalBox::Slot().FillWidth(1.25f).Padding(3,0,0,0)[Choice(TEXT("PTZ pole"),1)]]
							+SVerticalBox::Slot().AutoHeight().Padding(0,6,0,0)[SNew(SVerticalBox)
								.Visibility_Lambda([Big]{return Big->Heads() ? EVisibility::Visible : EVisibility::Collapsed;})
								+SVerticalBox::Slot().AutoHeight()[Label(TSAVUnits::Feet() ? TEXT("Schedule 40   /   18 in square baseplate") : TEXT("Schedule 40   /   45.72 cm square baseplate"),10)]
								+SVerticalBox::Slot().AutoHeight().Padding(0,5,0,2)[SNew(SCheckBox)
									.IsChecked_Lambda([Big]{return Big->Heads()==2 ? ECheckBoxState::Checked : ECheckBoxState::Unchecked;})
									.OnCheckStateChanged_Lambda([Big](ECheckBoxState State){Big->SetHeads(State==ECheckBoxState::Checked ? 2 : 1);})
									[Label(TEXT("Second PTZ camera on this pole"),11,FLinearColor::White,true)]]]
							+SVerticalBox::Slot().AutoHeight().Padding(0,8,0,6)[Label(TEXT("STAGING"),10,Turquoise,true)]
							+SVerticalBox::Slot().AutoHeight()
								[SNew(SCheckBox).IsChecked_Lambda([Big]{return Big->Rise()>0 ? ECheckBoxState::Checked : ECheckBoxState::Unchecked;})
								.OnCheckStateChanged_Lambda([Big](ECheckBoxState State){
									const float Available=Big->Layout.WallHeightCm-FTSAVEventVideo::CameraHeight-20.f;
									Big->SetRise(State==ECheckBoxState::Checked ? FMath::Clamp(Available,15.24f,FTSAVEventVideo::DefaultRise) : 0.f);
								})[Label(TSAVUnits::Feet() ? TEXT("Camera riser   4 x 4 ft") : TEXT("Camera riser   1.22 x 1.22 m"),11,FLinearColor::White,true)]]
							+SVerticalBox::Slot().AutoHeight().Padding(0,6,0,3)
								[SNew(SHorizontalBox).IsEnabled_Lambda([Big]{return Big->Rise()>0;})
								+SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0,0,10,0)
									[Label(FString::Printf(TEXT("Height (%s)"),TSAVUnits::DetailUnit()),11)]
								+SHorizontalBox::Slot().FillWidth(1)[SNew(SNumericEntryBox<float>).EditableTextBoxStyle(TSAVDialog::NumericStyle()).TypeInterface(MakeShared<TSAVCalc::TInterface<float>>()).MinFractionalDigits(0).MaxFractionalDigits(2)
									.MinValue(float(TSAVUnits::Short(15.24))).MaxValue(float(TSAVUnits::Short(FTSAVEventVideo::MaxRise)))
									.Value_Lambda([Big]{return float(TSAVUnits::Short(Big->Rise()>0 ? Big->Rise() : FTSAVEventVideo::DefaultRise));})
									.OnValueCommitted_Lambda([Big](float Value,ETextCommit::Type){
										if (Big->Rise()>0 && FMath::IsFinite(Value))
											Big->SetRise(FMath::Clamp(float(TSAVUnits::ShortCm(Value)),15.24f,FTSAVEventVideo::MaxRise));
									})]]
							+SVerticalBox::Slot().AutoHeight().Padding(0,5,0,4)[SNew(SCheckBox)
								.IsChecked_Lambda([Big]{return Big->Draft->Video.OperatorStairs.Contains(Big->Selected) ? ECheckBoxState::Checked : ECheckBoxState::Unchecked;})
								.OnCheckStateChanged_Lambda([Big](ECheckBoxState State){Big->SetOperator(State==ECheckBoxState::Checked ? 0 : INDEX_NONE);})
								[Label(TSAVUnits::Feet() ? TEXT("Operator deck   4 x 4 ft") : TEXT("Operator deck   1.22 x 1.22 m"),11,FLinearColor::White,true)]]
							+SVerticalBox::Slot().AutoHeight()[SNew(SVerticalBox)
								.Visibility_Lambda([Big]{return Big->Draft->Video.OperatorStairs.Contains(Big->Selected) ? EVisibility::Visible : EVisibility::Collapsed;})
								+SVerticalBox::Slot().AutoHeight().Padding(0,2,0,5)[Label(TEXT("Stairs as viewed facing the stage"),10)]
								+SVerticalBox::Slot().AutoHeight()[SNew(SHorizontalBox)
									+SHorizontalBox::Slot().FillWidth(1)[Choice(TEXT("Left"),1,true)]
									+SHorizontalBox::Slot().FillWidth(1).Padding(4,0)[Choice(TEXT("Rear"),0,true)]
									+SHorizontalBox::Slot().FillWidth(1)[Choice(TEXT("Right"),2,true)]]]]
						+SVerticalBox::Slot().AutoHeight()[SNew(SBox).IsEnabled_Lambda([Big]{
							return Big->Moves().Contains(Big->Selected);})[Button(TEXT("Reset selected"),[Big]{Big->ResetPositions(false);})]]
						+SVerticalBox::Slot().AutoHeight().Padding(0,6,0,20)[SNew(SBox).IsEnabled_Lambda([Big]{
							return !Big->Moves().IsEmpty();})[Button(TEXT("Reset all positions"),[Big]{Big->ResetPositions(true);})]]
						+SVerticalBox::Slot().AutoHeight()[Label(TEXT("PLACEMENT"),10,Turquoise,true)]
						+SVerticalBox::Slot().AutoHeight().Padding(0,6,0,10)[Label(bMonitor ?
						FString(TEXT("Drag a gold monitor between the stage and the first row. Leave the stairs clear. Each screen faces up toward the stage.")) : bForCamera ?
							FString(TEXT("Drag a blue camera to pin its whole setup. Gold marks a pinned camera. Move or reset red pins before building.")) : FString::Printf(
							TEXT("Drag to snap %s from the nearest wall or drape. Shift-drag to move freely. Gold outlines mark moved lights."),
							*Setback(FTSAVUplightPoint::SetbackCm)),11)]
						+SVerticalBox::Slot().AutoHeight()[Label(FString::Printf(TEXT("Arrow keys move by 1 %s. Hold Shift for 10. Scroll to zoom and drag empty space to pan."),TSAVUnits::DetailUnit()),11)]
						]]
						+SVerticalBox::Slot().AutoHeight().Padding(0,6,0,8)[SNew(STextBlock).Font(Font(11,true)).AutoWrapText(true)
							.ColorAndOpacity(FLinearColor(1,.65f,.25f)).Text_Lambda([Big]{
								return FText::FromString(Big->Problem.IsEmpty() && (Big->ActivePin==EPin::Confidence ? Big->Layout.ConfidenceConflicts.IsEmpty() : Big->ActivePin==EPin::Camera ? Big->Layout.CameraConflicts.IsEmpty() : Big->ManualCount()==Big->Moves().Num()) ?
									FString() : Big->Hint(Big->ActivePin));})]
						+SVerticalBox::Slot().AutoHeight()[SNew(SHorizontalBox)
							+SHorizontalBox::Slot().FillWidth(1).Padding(0,0,4,0)[Button(TEXT("Cancel"),[Big]{Big->CloseMap(false);})]
							+SHorizontalBox::Slot().FillWidth(1).Padding(4,0,0,0)[Button(TEXT("Apply"),[Big]{Big->CloseMap(true);},true)]]
					]]]]
				]);
			Panel->SetVisibility(EVisibility::Visible);
			FSlateApplication::Get().SetKeyboardFocus(Big);
			return Big;
		}
	private:
		FTSAVEventOptions* Draft=nullptr;
		TFunction<void()> Changed;
		TWeakPtr<SPlan> Preview;
		TWeakPtr<SBox> Host;
		TMap<int32,FVector2D> Initial,BeforeDrag;
		FTSAVEventVideo InitialVideo;
		bool bExpanded=false,bPanning=false,bMoving=false;
		EPin ActivePin=EPin::Light, HoverPin=EPin::Light;
		int32 PointCount(EPin Pin) const
		{
			return Pin==EPin::Confidence ? Layout.ConfidencePositions.Num() :
				Pin==EPin::Camera ? Layout.CameraPositions.Num() : Layout.Uplights.Num();
		}
		bool ValidPoint(int32 I,EPin Pin) const { return I>=0 && I<PointCount(Pin); }
		bool ValidPoint(int32 I) const { return ValidPoint(I,ActivePin); }
		const FVector& PointAt(int32 I,EPin Pin) const
		{
			return Pin==EPin::Confidence ? Layout.ConfidencePositions[I] :
				Pin==EPin::Camera ? Layout.CameraPositions[I] : Layout.Uplights[I].Position;
		}
		TMap<int32,FVector2D>& Moves() const
		{
			return ActivePin==EPin::Confidence ? Draft->Video.ConfidenceMoves :
				ActivePin==EPin::Camera ? Draft->Video.CameraMoves : Draft->Rig.UplightMoves;
		}
		float Rise() const { return Draft->Video.CameraRisers.FindRef(Selected); }
		int32 Heads() const { return Draft->Video.PTZHeads.FindRef(Selected); }
		void ChangeSupport(TFunctionRef<void(FTSAVEventVideo&)> Edit)
		{
			if (ActivePin!=EPin::Camera || !ValidPoint(Selected)) return;
			auto& V=Draft->Video;
			const auto Before=V;
			Edit(V);
			FTSAVEventLayout Proposed;
			FString Message;
			if (!FTSAVEventBuilder::Plan(*Draft,Proposed,Message) &&
				(Proposed.CameraPositions.IsEmpty() || Proposed.CameraConflicts.IsEmpty() || Proposed.CameraConflicts.Num()>=Layout.CameraConflicts.Num()))
			{
				V=Before;
				Problem=TEXT("Support unchanged. ")+Message;
				Invalidate(EInvalidateWidgetReason::Paint);
				return;
			}
			Problem.Reset();
			Replan();
		}
		void SetHeads(int32 Count)
		{
			ChangeSupport([&](FTSAVEventVideo& V){
				if (Count) V.PTZHeads.Add(Selected,Count);
				else V.PTZHeads.Remove(Selected);
			});
		}
		void SetOperator(int32 Side)
		{
			ChangeSupport([&](FTSAVEventVideo& V){
				if (Side==INDEX_NONE) V.OperatorStairs.Remove(Selected);
				else
				{
					if (!V.CameraRisers.Contains(Selected))
						V.CameraRisers.Add(Selected,FMath::Clamp(Layout.WallHeightCm-FTSAVEventVideo::CameraHeight-20.f,15.24f,FTSAVEventVideo::DefaultRise));
					V.OperatorStairs.Add(Selected,Side);
				}
			});
		}
		void SetRise(float Height)
		{
			if (ActivePin!=EPin::Camera || !ValidPoint(Selected)) return;
			if (Height>0 && Draft->RoomImport.HasRoomBounds() && FTSAVEventVideo::CameraHeight+Height+20>Layout.WallHeightCm)
			{
				Problem=TEXT("Too high for this ceiling. Choose a lower riser.");
				return;
			}
			ChangeSupport([&](FTSAVEventVideo& V){
				if (Height>0) V.CameraRisers.Add(Selected,Height);
				else { V.CameraRisers.Remove(Selected); V.OperatorStairs.Remove(Selected); }
			});
		}
		int32 Selected=INDEX_NONE, Hover=INDEX_NONE, Grabbed=INDEX_NONE;
		FVector2f GrabOffset=FVector2f::ZeroVector, Press=FVector2f::ZeroVector, Pan=FVector2f::ZeroVector;
		float Zoom=1;
		FString Problem;

		void CopyPlan(const SPlan& Source)
		{
			Options=Source.Options;
			Layout=Source.Layout;
			Stairs=Source.Stairs;
			FOHStairs=Source.FOHStairs;
		}
		void Replan()
		{
			const auto Mini=Preview.Pin();
			// Refresh rebinds the callback on the preview. Keep the active delegate alive.
			const auto Notify=Mini ? Mini->Changed : Changed;
			if (Notify) Notify();
			if (Mini) CopyPlan(*Mini);
			Invalidate(EInvalidateWidgetReason::Paint);
		}
		void CloseMap(bool bApply)
		{
			const auto Mini=Preview.Pin();
			const auto Panel=Host.Pin();
			if (!Mini || !Panel) return;
			if (!bApply)
			{
				Moves()=Initial;
				if (ActivePin==EPin::Camera) Draft->Video=InitialVideo;
				Replan();
			}
			Mini->ActivePin=ActivePin;
			Mini->Selected=Selected;
			Mini->Invalidate(EInvalidateWidgetReason::Paint);
			Panel->SetVisibility(EVisibility::Collapsed);
			Panel->SetContent(SNullWidget::NullWidget);
			FSlateApplication::Get().SetKeyboardFocus(Mini);
		}
		int32 ManualCount() const
		{
			if (ActivePin==EPin::Confidence) return Layout.MovedConfidence.Num();
			if (ActivePin==EPin::Camera) return Layout.MovedCameras.Num();
			int32 Count=0;
			for (const auto& P:Layout.Uplights) if (P.bManual) ++Count;
			return Count;
		}
		static FString Setback(double Cm)
		{
			return TSAVUnits::Number(TSAVUnits::Short(Cm),2)+TEXT(" ")+TSAVUnits::DetailUnit();
		}
		FString Readout() const
		{
			if (!ValidPoint(Selected)) return FString();
			if (ActivePin==EPin::Camera)
			{
				const auto& C=Layout.CameraPositions[Selected];
				const FString Shot=Heads()==2 ? FString::Printf(TEXT("CAM %d + %d"),Selected+1,Draft->Video.SecondaryNumber(Selected)) :
					FString::Printf(TEXT("CAM %d"),Selected+1);
				return FString::Printf(TEXT("%s   /   %s\nLens height         %s\nFrom left wall      %s\nFrom top wall      %s"),
					*Shot,Layout.MovedCameras.Contains(Selected) ? TEXT("Manual") : TEXT("Automatic"),*TSAVUnits::Length(C.Z),
					*TSAVUnits::Length(Layout.RoomWidthCm*.5+C.Y),*TSAVUnits::Length(Layout.UpstageCm+Layout.StageDepthCm*.5-C.X));
			}
			if (ActivePin==EPin::Confidence)
			{
				const auto& P=Layout.ConfidencePositions[Selected];
				return FString::Printf(TEXT("%.0f in   /   %s   /   %s\nFrom stage edge   %s\nFrom center   %s %s"),
					Options.Video.ConfidenceInches,*Options.Video.ConfidenceBus(Selected).ToString(),
					Layout.MovedConfidence.Contains(Selected) ? TEXT("Manual") : TEXT("Automatic"),
					*TSAVUnits::Length(-Layout.StageDepthCm*.5-P.X),*TSAVUnits::Length(FMath::Abs(P.Y)),
					FMath::Abs(P.Y)<.01 ? TEXT("") : P.Y<0 ? TEXT("left") : TEXT("right"));
			}
			const auto& Light=Layout.Uplights[Selected];
			const auto& P=Light.Position;
			const double Left=Layout.RoomWidthCm*.5+P.Y, Top=Layout.UpstageCm+Layout.StageDepthCm*.5-P.X;
			const bool Cloth=Light.Outward.X>0 && Layout.DrapeWidth>0 && FMath::Abs(P.Y)<=Layout.DrapeWidth*.5;
			const TCHAR* Face=Cloth ? TEXT("drape") : Light.Outward.X>0 ? TEXT("top wall") :
				Light.Outward.X<0 ? TEXT("rear wall") : Light.Outward.Y<0 ? TEXT("left wall") : TEXT("right wall");
			const double Gap=Cloth ? Layout.DrapeX-P.X : Light.Outward.X>0 ? Top :
				Light.Outward.X<0 ? Layout.RoomDepthCm-Top : Light.Outward.Y<0 ? Left : Layout.RoomWidthCm-Left;
			return FString::Printf(TEXT("%s   /   %d moved\nFacing %s   /   %s away\n\nFrom left wall      %s\nFrom top wall      %s"),
				Light.bManual ? TEXT("Manual") : TEXT("Automatic"),ManualCount(),
				Face,*Setback(Gap),*TSAVUnits::Length(Left),*TSAVUnits::Length(Top));
		}
		void ResetPositions(bool bAll)
		{
			if (bAll) Moves().Reset();
			else Moves().Remove(Selected);
			Problem.Reset();
			Replan();
			if (Zoom>1) Fit();
		}
		void Step(int32 Delta)
		{
			const int32 N=PointCount(ActivePin);
			if (!N) return;
			Selected=(Selected+N+Delta)%N;
			Problem.Reset();
			if (Zoom>1) Fit();
			Invalidate(EInvalidateWidgetReason::Paint);
		}
		bool bFrameStage=false;
		virtual void Tick(const FGeometry& G,const double Now,const float Delta) override
		{
			if (!bFrameStage) return;
			const FVector2f Size(G.GetLocalSize());
			if (Size.X<120 || Size.Y<100) return;
			bFrameStage=false;
			const auto Map=View(Size);
			float Width=Layout.StageWidthCm+150.f;
			for (const auto& P:Layout.ConfidencePositions)
				Width=FMath::Max(Width,float(FMath::Abs(P.Y)*2.+ATSAVConfidenceMonitor::SizeCm(Options.Video.ConfidenceInches).Y+80.));
			Zoom=FMath::Clamp(FMath::Min(Size.X/Width,Size.Y/(Layout.StageDepthCm+Layout.ApronCm+180.f))/Map.Scale,1.f,8.f);
			const auto Center=Map.Screen(FVector(-Layout.ApronCm*.5,0,0));
			SetPan((Size*.5f-Center)*Zoom,Size);
		}
		void Fit()
		{
			Pan=FVector2f::ZeroVector;
			Zoom=1;
			Invalidate(EInvalidateWidgetReason::Paint);
		}

		// Both plan sizes share one transform. +X is upstage and +Y is house right.
		struct FView
		{
			float Scale,Mid,Top,Origin;
			FVector2f Screen(const FVector& World) const
			{
				return FVector2f(Mid+World.Y*Scale,Origin-World.X*Scale);
			}
			FVector2D Floor(const FVector2f& Pixel) const
			{
				return FVector2D((Origin-Pixel.Y)/Scale,(Pixel.X-Mid)/Scale);
			}
		};
		FView View(const FVector2f Size) const
		{
			const float Margin=bExpanded ? 28.f : 7.f;
			const float Scale=Zoom*FMath::Max(.0001f,FMath::Min(
				(Size.X-2*Margin)/FMath::Max(1.f,Layout.RoomWidthCm),
				(Size.Y-2*Margin)/FMath::Max(1.f,Layout.RoomDepthCm)));
			const float Top=(Size.Y-Scale*Layout.RoomDepthCm)*.5f+Pan.Y;
			return {Scale,Size.X*.5f+Pan.X,Top,Top+Scale*(Layout.UpstageCm+.5f*Layout.StageDepthCm)};
		}
		int32 Nearest(const FView& Map,FVector2f Pixel,EPin* HitPin=nullptr) const
		{
			float Best=FMath::Square(bExpanded ? 15.f : 9.f);
			int32 Index=INDEX_NONE;
			for (const auto Pin:{EPin::Light,EPin::Camera,EPin::Confidence})
			{
				if (bExpanded && Pin!=ActivePin) continue;
				for (int32 I=0;I<PointCount(Pin);++I)
				{
					const auto Delta=Map.Screen(PointAt(I,Pin))-Pixel;
					float Distance=Delta.SizeSquared();
					if (Pin==EPin::Confidence)
					{
						const auto Half=ATSAVConfidenceMonitor::SizeCm(Options.Video.ConfidenceInches)*(.5*Map.Scale);
						if (FMath::Abs(Delta.X)<=Half.Y && FMath::Abs(Delta.Y)<=Half.X) Distance=0;
					}
					if (Distance<Best)
					{
						Best=Distance;
						Index=I;
						if (HitPin) *HitPin=Pin;
					}
				}
			}
			return Index;
		}
		bool Place(FVector2D XY,bool bSnap)
		{
			if (!Draft || !(ActivePin==EPin::Confidence ? FTSAVEventBuilder::MoveConfidence(*Draft,Layout,Selected,XY,&Problem) :
				ActivePin==EPin::Camera ? FTSAVEventBuilder::MoveCamera(*Draft,Layout,Selected,XY,&Problem) :
				FTSAVEventBuilder::MoveUplight(*Draft,Layout,Selected,XY,bSnap,&Problem)))
			{
				Invalidate(EInvalidateWidgetReason::Paint);
				return false;
			}
			Replan();
			return true;
		}
		bool BeginGrab(const FView& Map,FVector2f Pixel)
		{
			Selected=Nearest(Map,Pixel,&ActivePin);
			Problem.Reset();
			if (Selected==INDEX_NONE || !Draft) return false;
			Grabbed=Selected;
			GrabOffset=Map.Screen(PointAt(Grabbed,ActivePin))-Pixel;
			Press=Pixel;
			BeforeDrag=Moves();
			bMoving=false;
			return true;
		}
		void DragTo(const FView& Map,FVector2f Pixel,bool bSnap)
		{
			if (Grabbed==INDEX_NONE || (!bMoving && (Pixel-Press).SizeSquared()<4)) return;
			bMoving=true;
			Place(Map.Floor(Pixel+GrabOffset),bSnap);
		}
		void EndGrab(bool bCancel)
		{
			if (Grabbed!=INDEX_NONE && bMoving && ActivePin!=EPin::Light && !bCancel && !Problem.IsEmpty())
			{
				// A blocked final pixel must not undo an otherwise successful drag.
				Problem=TEXT("Kept the last clear position. ")+Problem;
			}
			else if (Grabbed!=INDEX_NONE && bMoving && (bCancel || !Problem.IsEmpty()))
			{
				FString Message=Problem;
				Moves()=BeforeDrag;
				Replan();
				Problem=bCancel ? FString() : Message;
			}
			BeforeDrag.Reset();
			bPanning=bMoving=false;
			Grabbed=INDEX_NONE;
			Invalidate(EInvalidateWidgetReason::Paint);
		}
		void SetPan(FVector2f Value,FVector2f Size)
		{
			const auto Limit=Size*((Zoom-1)*.5f);
			Pan=FVector2f(FMath::Clamp(Value.X,-Limit.X,Limit.X),FMath::Clamp(Value.Y,-Limit.Y,Limit.Y));
			Invalidate(EInvalidateWidgetReason::Paint);
		}
	public:
		virtual bool SupportsKeyboardFocus() const override {return !Layout.Uplights.IsEmpty() || !Layout.CameraPositions.IsEmpty() || !Layout.ConfidencePositions.IsEmpty();}
		virtual FCursorReply OnCursorQuery(const FGeometry& G,const FPointerEvent& E) const override
		{
			if (Grabbed!=INDEX_NONE || bPanning) return FCursorReply::Cursor(EMouseCursor::GrabHandClosed);
			if (Zoom>1 || Nearest(View(FVector2f(G.GetLocalSize())),FVector2f(G.AbsoluteToLocal(E.GetScreenSpacePosition())))!=INDEX_NONE)
				return FCursorReply::Cursor(EMouseCursor::GrabHand);
			return FCursorReply::Unhandled();
		}
		virtual FReply OnMouseButtonDown(const FGeometry& G,const FPointerEvent& E) override
		{
			if (!Draft || !SupportsKeyboardFocus() || HasMouseCapture()) return FReply::Unhandled();
			const auto Map=View(FVector2f(G.GetLocalSize()));
			const FVector2f Pixel(G.AbsoluteToLocal(E.GetScreenSpacePosition()));
			if (E.GetEffectingButton()==EKeys::RightMouseButton)
			{
				const int32 I=Nearest(Map,Pixel,&ActivePin);
				if (I==INDEX_NONE) return FReply::Unhandled();
				Selected=I;
				ResetPositions(false);
				return FReply::Handled();
			}
			if (E.GetEffectingButton()!=EKeys::LeftMouseButton) return FReply::Unhandled();
			if (Nearest(Map,Pixel)==INDEX_NONE)
			{
				if (Zoom<=1) return FReply::Unhandled();
				Press=Pixel-Pan;
				bPanning=true;
			}
			else BeginGrab(Map,Pixel);
			Invalidate(EInvalidateWidgetReason::Paint);
			return FReply::Handled().CaptureMouse(SharedThis(this)).SetUserFocus(SharedThis(this),EFocusCause::Mouse);
		}
		virtual FReply OnMouseMove(const FGeometry& G,const FPointerEvent& E) override
		{
			const FVector2f Size(G.GetLocalSize()),Pixel(G.AbsoluteToLocal(E.GetScreenSpacePosition()));
			if (bPanning) SetPan(Pixel-Press,Size);
			else if (Grabbed!=INDEX_NONE) DragTo(View(Size),Pixel,!E.IsShiftDown());
			else
			{
				const EPin PreviousPin=HoverPin;
				const int32 I=Nearest(View(Size),Pixel,&HoverPin);
				if (Hover!=I || PreviousPin!=HoverPin) { Hover=I; Invalidate(EInvalidateWidgetReason::Paint); }
				return FReply::Unhandled();
			}
			return FReply::Handled();
		}
		virtual FReply OnMouseButtonUp(const FGeometry& G,const FPointerEvent& E) override
		{
			if (E.GetEffectingButton()!=EKeys::LeftMouseButton || !HasMouseCapture()) return FReply::Unhandled();
			const auto Map=View(FVector2f(G.GetLocalSize()));
			const FVector2f Pixel(G.AbsoluteToLocal(E.GetScreenSpacePosition()));
			DragTo(Map,Pixel,!E.IsShiftDown());
			EndGrab(false);
			Hover=Nearest(Map,Pixel,&HoverPin);
			return FReply::Handled().ReleaseMouseCapture();
		}
		virtual void OnMouseCaptureLost(const FCaptureLostEvent& Event) override
		{
			if (Grabbed!=INDEX_NONE || bPanning) EndGrab(true);
			SLeafWidget::OnMouseCaptureLost(Event);
		}
		virtual void OnMouseLeave(const FPointerEvent& E) override
		{
			Hover=INDEX_NONE;
			Invalidate(EInvalidateWidgetReason::Paint);
			SLeafWidget::OnMouseLeave(E);
		}
		virtual FReply OnMouseWheel(const FGeometry& G,const FPointerEvent& E) override
		{
			if (!bExpanded || HasMouseCapture()) return FReply::Unhandled();
			const FVector2f Size(G.GetLocalSize()),Pixel(G.AbsoluteToLocal(E.GetScreenSpacePosition()));
			const auto Offset=Pixel-Size*.5f;
			const float Old=Zoom;
			Zoom=FMath::Clamp(Zoom*FMath::Pow(1.25f,E.GetWheelDelta()),1.f,8.f);
			SetPan(Offset-(Offset-Pan)*(Zoom/Old),Size);
			return FReply::Handled();
		}
		virtual FReply OnKeyDown(const FGeometry&,const FKeyEvent& E) override
		{
			const auto Key=E.GetKey();
			if (Key==EKeys::Escape)
			{
				if (HasMouseCapture()) { EndGrab(true); return FReply::Handled().ReleaseMouseCapture(); }
				if (bExpanded) { CloseMap(false); return FReply::Handled(); }
			}
			if (HasMouseCapture() || !ValidPoint(Selected)) return FReply::Unhandled();
			const int32 DX=int32(Key==EKeys::Up)-int32(Key==EKeys::Down);
			const int32 DY=int32(Key==EKeys::Right)-int32(Key==EKeys::Left);
			if (!DX && !DY) return FReply::Unhandled();
			const auto P=FVector2D(PointAt(Selected,ActivePin));
			Place(P+FVector2D(DX,DY)*TSAVUnits::ShortCm(E.IsShiftDown()?10:1),false);
			return FReply::Handled();
		}

#if !UE_BUILD_SHIPPING
		void ReviewConfidence()
		{
			if (!Draft || Layout.ConfidencePositions.Num()!=2) return;
			const auto Home=Layout.ConfidencePositions;
			const auto First=OpenMap(EPin::Confidence);
			if (!First || !First->Place(FVector2D(Home[0])+FVector2D(-25,0),false)) return;
			First->CloseMap(false);
			if (!Draft->Video.ConfidenceMoves.IsEmpty() || Home!=Layout.ConfidencePositions) return;
			const auto Big=OpenMap(EPin::Confidence);
			if (!Big) return;
			TSAVDragReview::AfterLayout([Big,Home]{
				const auto& G=Big->GetCachedGeometry();
				const auto Map=Big->View(FVector2f(G.GetLocalSize()));
				const FVector Goal=Home[0]+FVector(-45,25,0);
				const bool bRouted=TSAVDragReview::Drag(Big.ToSharedRef(),G.LocalToAbsolute(Map.Screen(Home[0])),G.LocalToAbsolute(Map.Screen(Goal)));
				const bool bSuccess=bRouted && Big->Layout.MovedConfidence.Contains(0) && Big->Layout.ConfidencePositions.Num()==2 &&
					Big->Layout.ConfidencePositions[0].Equals(Goal,.1) && Big->Layout.ConfidencePositions[1].Equals(Home[1],.1);
				UE_LOG(LogTSAVPrevisRuntime,Display,TEXT("TSAV_CONFIDENCE_MAP_%s routed=%d cancel=1 %s"),bSuccess ? TEXT("PASS") : TEXT("FAIL"),bRouted,*Big->Problem);
			});
		}
		void ReviewCameras()
		{
			if (!Draft || Layout.CameraPositions.Num()<2) return;
			const auto Home=Layout.CameraPositions;
			const auto First=OpenMap(EPin::Camera);
			if (!First) return;
			First->SetHeads(1);
			First->SetHeads(2);
			First->SetOperator(1);
			if (First->Heads()!=2 || First->Rise()<=0 || Draft->Video.OperatorStairs.FindRef(0)!=1) return;
			First->SetRise(0);
			if (!Draft->Video.OperatorStairs.IsEmpty()) return;
			First->SetRise(91.44f);
			First->Place(FVector2D(Layout.DeskX+165,Layout.RoomWidthCm*.5-125.),false);
			const bool bMoved=First->Layout.MovedCameras.Contains(0) && First->Layout.CameraPositions[0].Z>310.;
			First->CloseMap(false);
			if (!bMoved || !Draft->Video.CameraRisers.IsEmpty() || !Draft->Video.CameraMoves.IsEmpty() || !Draft->Video.PTZHeads.IsEmpty() ||
				Layout.CameraPositions!=Home) return;
			const auto Big=OpenMap(EPin::Camera);
			if (!Big) return;
			Big->SetRise(FTSAVEventVideo::DefaultRise);
			TSAVDragReview::AfterLayout([Big]{
				const auto& G=Big->GetCachedGeometry();
				const auto Map=Big->View(FVector2f(G.GetLocalSize()));
				if (Big->Layout.CameraPositions.Num()<2) return;
				const auto Start=Big->Layout.CameraPositions[0];
				const FVector Goal(Start.X,125.-Big->Layout.RoomWidthCm*.5,Start.Z);
				const bool bRouted=TSAVDragReview::Drag(Big.ToSharedRef(),G.LocalToAbsolute(Map.Screen(Start)),G.LocalToAbsolute(Map.Screen(Goal)));
				const bool bSuccess=bRouted && Big->Layout.MovedCameras.Contains(0) && Big->Layout.CameraPositions.Num()>=2 &&
					Big->Layout.CameraPositions[0].Equals(Goal,.1) && Big->Layout.CameraPositions[1].Z==FTSAVEventVideo::CameraHeight &&
					FMath::Abs(Start.Z-FTSAVEventVideo::CameraHeight-FTSAVEventVideo::DefaultRise)<.01;
				Big->SetHeads(2);
				Big->SetOperator(2);
				const bool bSupports=Big->Problem.IsEmpty() && Big->Heads()==2 && Big->Draft->Video.OperatorStairs.FindRef(0)==2 &&
					Big->Layout.CameraPositions.IsValidIndex(0) && Big->Layout.CameraPositions[0].Equals(Goal,.1);
				UE_LOG(LogTSAVPrevisRuntime,Display,TEXT("TSAV_CAMERA_MAP_%s routed=%d cancel=1 riser=1 supports=%d %s"),bSuccess && bSupports ? TEXT("PASS") : TEXT("FAIL"),bRouted,bSupports,*Big->Problem);
			});
		}
		void Review()
		{
			// Exercise hit testing, transforms, the real draft callback, rejection and both resets.
			auto Drag=[](SPlan& Plan,FVector2f Size)
			{
				const auto Map=Plan.View(Size);
				for (int32 I=0;I<Plan.Layout.Uplights.Num();++I)
				{
					const auto Point=Plan.Layout.Uplights[I];
					if (FMath::Abs(Point.Outward.Y)<.9) continue;
					const auto Origin=Map.Screen(Point.Position);
					for (float Delta : {85.f,-85.f,50.f,-50.f})
					{
						const auto Target=Point.Position+FVector(Delta,0,0);
						if (!Plan.BeginGrab(Map,Origin) || Plan.Grabbed!=I) return false;
						Plan.DragTo(Map,Map.Screen(Target),false);
						Plan.EndGrab(false);
						if (!Plan.Layout.Uplights.IsValidIndex(I)) return false;
						const auto Moved=Plan.Layout.Uplights[I];
						if (!Moved.bManual || !Moved.Position.Equals(Target,.05)) continue;
						if (!Plan.BeginGrab(Map,Map.Screen(Moved.Position))) return false;
						Plan.DragTo(Map,Map.Screen(FVector::ZeroVector),true);
						Plan.EndGrab(false);
						const bool bRejected=!Plan.Problem.IsEmpty() && Plan.Layout.Uplights[I].Position.Equals(Moved.Position,.05);
						Plan.Problem.Reset();
						return bRejected;
					}
				}
				return false;
			};
			bool bPassed=Drag(*this,FVector2f(364,200));
			ResetPositions(false);
			bPassed &= ManualCount()==0;
			const auto Big=OpenMap();
			if (Big)
			{
				bPassed &= Drag(*Big,FVector2f(794,670));
				Big->ResetPositions(true);
				bPassed &= ManualCount()==0 && Big->ManualCount()==0 && Draft->Rig.UplightMoves.IsEmpty();
				bPassed &= Drag(*Big,FVector2f(794,670)) && ManualCount()==1;
				TSAVDragReview::AfterLayout([Big]{
					const auto& G=Big->GetCachedGeometry();
					const auto Map=Big->View(FVector2f(G.GetLocalSize()));
					const int32 Id=Big->Selected;
					if (!Big->Layout.Uplights.IsValidIndex(Id)) return;
					const auto Start=Big->Layout.Uplights[Id].Position;
					const auto Goal=Start-FVector(28,0,0);
					const bool bRouted=TSAVDragReview::Drag(Big.ToSharedRef(),G.LocalToAbsolute(Map.Screen(Start)),G.LocalToAbsolute(Map.Screen(Goal)));
					const bool bMoved=Big->Layout.Uplights.IsValidIndex(Id) && FMath::Abs(Big->Layout.Uplights[Id].Position.X-Goal.X)<.1;
					UE_LOG(LogTSAVPrevisRuntime,Display,TEXT("TSAV_MAP_POINTER_%s routed=%d moved=%d"),bRouted && bMoved?TEXT("PASS"):TEXT("FAIL"),bRouted,bMoved);
				});
			}
			else bPassed=false;
			UE_LOG(LogTSAVPrevisRuntime,Display,TEXT("TSAV_UPLIGHT_MAP_%s count=%d moved=%d"),
				bPassed ? TEXT("PASS") : TEXT("FAIL"),Layout.Uplights.Num(),ManualCount());
		}
#endif
		virtual FVector2D ComputeDesiredSize(float) const override { return FVector2D(260,200); }
		virtual int32 OnPaint(const FPaintArgs&, const FGeometry& G, const FSlateRect&,
			FSlateWindowElementList& Out, int32 Layer, const FWidgetStyle&, bool) const override
		{
			if (Layout.RoomWidthCm <= 0 || Layout.RoomDepthCm <= 0) return Layer;
			const FVector2f S(G.GetLocalSize());
			auto Rect=[&](float X,float Y,float W,float H,FLinearColor Color)
			{
				if(W>0 && H>0) FSlateDrawElement::MakeBox(Out, ++Layer,
					G.ToPaintGeometry(FVector2f(W,H), FSlateLayoutTransform(FVector2f(X,Y))), Fill(), ESlateDrawEffect::None, Color);
			};
			auto Caption=[&](float X,float Y,const FString& Value,FLinearColor Color)
			{
				FSlateDrawElement::MakeText(Out,++Layer,G.ToPaintGeometry(FVector2f(64,16),
					FSlateLayoutTransform(FVector2f(X,Y))),Value,Font(8,true),ESlateDrawEffect::None,Color);
			};
			const auto Map=View(S);
			const float Scale=Map.Scale,M=Map.Mid,Y=Map.Top;
			const float W=Scale*Layout.RoomWidthCm,H=Scale*Layout.RoomDepthCm,X=M-W*.5f;
			Rect(X-1,Y-1,W+2,H+2,FLinearColor(.12f,.22f,.29f));
			Rect(X,Y,W,H,Options.bOutdoor ? FLinearColor(.026f,.082f,.057f) : Ink);
			float SW=Scale*Layout.StageWidthCm, SD=Scale*Layout.StageDepthCm, Top=Y+Scale*Layout.UpstageCm;
			if (Layout.DrapeWidth>0)
			{
				const float DW=Layout.DrapeWidth*Scale;
				const float DY=Top+SD*.5f-Layout.DrapeX*Scale;
				Rect(M-DW*.5f-1,DY-1,DW+2,4,Muted);
				Rect(M-DW*.5f,DY,DW,2,FLinearColor::FromSRGBColor(Options.Drape.Color));
			}
			Rect(M-SW/2,Top,SW,SD,FLinearColor(.046f,.27f,.29f));
			Rect(M-SW/2,Top+SD-2,SW,2,Turquoise);
			if (bExpanded && SW>52 && SD>23) Caption(M-17,Top+SD*.5f-6,TEXT("STAGE"),FLinearColor::White);
			if (Layout.BackdropPath.Num()>1)
			{
				TArray<FVector2f> Points;
				for (const auto& P:Layout.BackdropPath)
					Points.Emplace(M+P.Y*Scale,Top+SD*.5f-P.X*Scale);
				FSlateDrawElement::MakeLines(Out,++Layer,G.ToPaintGeometry(),Points,ESlateDrawEffect::None,
					FLinearColor(1.f,.51f,.09f),true,3.f);
			}
			for (const auto& Stair : Stairs)
			{
				const float Run=FTSAVStagePlan::TreadCm*Options.Stage.Steps*Scale;
				const float Span=Stair.Length*Scale;
				const float Offset=Stair.Offset*Scale;
				if (Stair.Edge==0 || Stair.Edge==3)
					Rect(M+Offset-Span*.5f,Stair.Edge==0 ? Top+SD : Top-Run,Span,Run,Turquoise);
				else
					Rect(Stair.Edge==1 ? M-SW*.5f-Run : M+SW*.5f,Top+SD*.5f-Offset-Span*.5f,Run,Span,Turquoise);
			}
			for(int Side : {-1,1})
			{
				const float Screen=Layout.ScreenWidthCm*Scale;
				const bool bSide=Options.Video.Placement==ETSAVWallPlacement::Both ||
					(Side<0 ? Options.Video.Placement==ETSAVWallPlacement::HouseLeft : Options.Video.Placement==ETSAVWallPlacement::HouseRight);
				if(Options.bVideo && bSide)
				{
					const float Mid=M+Side*(SW*.5f+Layout.WingCm*Scale+Screen*.5f);
					const float Face=Top+SD*.5f;
					Rect(Mid-Screen*.5f,Face,Screen,3,FLinearColor(.11f,.56f,1));
					if (Options.Video.bProjection)
					{
						const auto& Spec=Options.Video.Projection;
						const float Lens=Face+(Spec.bRear ? -1.f : 1.f)*Scale*Spec.Distance;
						const float Chassis=FMath::Max(4.f,66.f*Scale);
						FSlateDrawElement::MakeLines(Out,++Layer,G.ToPaintGeometry(),
							{FVector2f(Mid-Screen*.5f,Face),FVector2f(Mid,Lens),FVector2f(Mid+Screen*.5f,Face)},
							ESlateDrawEffect::None,FLinearColor(.18f,.65f,1.f,.74f),true,1.3f);
						Rect(Mid-Chassis*.46f,Spec.bRear ? Lens-Chassis : Lens,Chassis*.92f,Chassis,FLinearColor(.32f,.77f,1));
					}
				}
				if (Options.bAudio)
				{
					const FVector2f P(M+Side*(SW*.5f+Layout.PAOffsetCm*Scale),Top+SD-40.f*Scale);
					const float Angle=Options.bAdvanced ? FMath::DegreesToRadians(Options.Audio.ToeInDeg)*Side : 0.f;
					const FVector2f Aim(-FMath::Sin(Angle),FMath::Cos(Angle));
					const FVector2f HalfFace=FVector2f(Aim.Y,-Aim.X)*(bExpanded ? 6.f : 3.f);
					FSlateDrawElement::MakeLines(Out,++Layer,G.ToPaintGeometry(),{P-HalfFace,P+HalfFace},
						ESlateDrawEffect::None,Muted,true,bExpanded ? 6.f : 3.f);
					if (Options.bAdvanced)
						FSlateDrawElement::MakeLines(Out,++Layer,G.ToPaintGeometry(),{P,P+Aim*(bExpanded ? 17.f : 9.f)},
							ESlateDrawEffect::None,FLinearColor(1.f,.7f,.25f),true,1.5f);
				}
			}
			if (Options.bAdvanced && Options.bAudio && !Layout.FillCenters.IsEmpty())
				if (const auto* Model=FTSAVAudioCatalog::Find(Options.Audio.Fill))
				{
					const float Span=FMath::Max(1.f,(Options.Audio.bRotateFills ? Model->HeightCm : Model->WidthCm)*Scale);
					const float Depth=FMath::Max(1.f,Model->DepthCm*Scale);
					for (float Center:Layout.FillCenters)
						Rect(M+Center*Scale-Span*.5f,Top+SD-4.f*Scale-Depth,Span,Depth,FLinearColor(.9f,.7f,.35f));
				}
			const int32 StageLights=Layout.Lights-Layout.Uplights.Num();
			for(int I=0;I<StageLights;++I) Rect(M-SW/2+SW*(I+.5f)/StageLights-1.5f,Top+2,3,3,FLinearColor(1,.55f,.1f));
			const float Desk=M+Layout.DeskY*Scale;
			const float OpsY=Top+SD*.5f-Layout.DeskX*Scale;
			const FLinearColor SeatColor=Layout.Tables ? FLinearColor(.9f,.52f,.18f) : Muted;
			const int32 Capacity=FMath::Max(1,FTSAVEventBuilder::SeatsPerTable(Layout.Seating));
			for (const auto& Section : Layout.Sections)
			{
				const int32 Units=(Section.Guests+Capacity-1)/Capacity;
				const int32 Rows=(Units+Section.Columns-1)/Section.Columns;
				const float SX=M+(Section.Center.Y-Section.Width*.5f)*Scale;
				const float SY=Top+SD*.5f-(Section.Center.X+Section.Depth*.5f)*Scale;
				const float DX=Section.Width*Scale/Section.Columns;
				const float DY=Section.Depth*Scale/Rows;
				if (DX<3 || DY<3 || Options.Guests>1500)
				{
					Rect(SX+.3f,SY+.3f,FMath::Max(.5f,Section.Width*Scale-.6f),FMath::Max(.5f,Section.Depth*Scale-.6f),SeatColor*.65f);
					continue;
				}
				for (int32 I=0;I<Units;++I)
				{
					const float PX=SX+(I%Section.Columns+.5f)*DX, PY=SY+(I/Section.Columns+.5f)*DY;
					const float D=FMath::Min3(DX*.65f,DY*.62f,Layout.Tables ? 14.f : 6.f);
					Rect(PX-D*.5f,PY-D*.5f,D,D,SeatColor);
				}
			}
			if (Options.FOH.bEnabled)
			{
				const float DeckW=Options.FOH.Width*Scale, DeckD=Options.FOH.Depth*Scale;
				const float DeckTop=OpsY-FTSAVFOHStage::FrontX*Scale;
				Rect(Desk-DeckW*.5f,DeckTop,DeckW,DeckD,FLinearColor(.09f,.36f,.42f));
				for (const auto& Stair : FOHStairs)
				{
					const float Run=FTSAVStagePlan::TreadCm*Options.FOH.Treads()*Scale;
					const float Span=Stair.Length*Scale;
					if (Stair.Edge==0) Rect(Desk-Span*.5f,DeckTop+DeckD,Span,Run,Turquoise);
					else Rect(Stair.Edge==1?Desk-DeckW*.5f-Run:Desk+DeckW*.5f,
						DeckTop+DeckD*.5f-Stair.Offset*Scale-Span*.5f,Run,Span,Turquoise);
				}
			}
			const float WorkWidth=Options.FOH.TableSpan()*Scale;
			const float WorkDepth=FMath::Max(3.f,90.f*Scale);
			const float TableWidth=FTSAVFOHStage::TableLength*Scale;
			for (int32 I=0; I<Options.FOH.TableCount; ++I)
				Rect(Desk-WorkWidth*.5f+I*TableWidth,OpsY-WorkDepth*.5f,
					TableWidth-FMath::Min(1.f,TableWidth*.08f),WorkDepth,Turquoise);
			if (bExpanded && WorkWidth>34) Caption(Desk-11,OpsY+WorkDepth*.5f+1,TEXT("FOH"),FLinearColor::White);
			const FLinearColor Gold(1.f,.58f,.12f);
			for (int32 I=0; I<Layout.ConfidencePositions.Num(); ++I)
			{
				const auto P=Map.Screen(Layout.ConfidencePositions[I]);
				const auto Size=ATSAVConfidenceMonitor::SizeCm(Options.Video.ConfidenceInches);
				const bool bLarge=bExpanded && ActivePin==EPin::Confidence;
				const bool bPicked=ActivePin==EPin::Confidence && I==Selected;
				const bool bOver=HoverPin==EPin::Confidence && I==Hover;
				const float Width=FMath::Max(float(Size.Y)*Scale,bLarge ? 26.f : 10.f);
				const float Height=FMath::Max(float(Size.X)*Scale,bLarge ? 17.f : 5.f);
				const float Left=P.X-Width*.5f, Upper=P.Y-Height*.5f;
				if (bPicked || bOver) Rect(Left-4,Upper-4,Width+8,Height+8,bPicked ? Turquoise : FLinearColor::White);
				Rect(Left-2,Upper-2,Width+4,Height+4,Ink);
				Rect(Left,Upper,Width,Height,Layout.ConfidenceConflicts.Contains(I) ? FLinearColor(1,.08f,.04f) : Gold);
				if (bLarge) Caption(P.X-3.3f,P.Y-6.5f,FString::FromInt(I+1),Ink);
			}
			for (int32 I=0;I<Layout.CameraPositions.Num();++I)
			{
				const auto& C=Layout.CameraPositions[I];
				const auto P=Map.Screen(C);
				const bool bPicked=ActivePin==EPin::Camera && I==Selected;
				const bool bActive=bPicked || (HoverPin==EPin::Camera && I==Hover);
				const bool bLarge=bExpanded && ActivePin==EPin::Camera;
				const float R=bLarge ? 10.f : 4.f;
				const FLinearColor Blue(.12f,.55f,1.f);
				if (bLarge)
				{
					const bool Dual=Options.Video.PTZHeads.FindRef(I)==2;
					for (int32 Head=0;Head<(Dual ? 2 : 1);++Head)
					{
						const int32 Shot=Head ? Options.Video.SecondaryNumber(I)-1 : I;
						const auto Start=P+FVector2f(Dual ? (Head ? 19.f : -19.f)*Scale : 0.f,0);
						FSlateDrawElement::MakeLines(Out,++Layer,G.ToPaintGeometry(),{Start,Map.Screen(Layout.CameraTarget(Shot))},
							ESlateDrawEffect::None,bPicked ? Turquoise : FLinearColor(.10f,.25f,.46f),true,bPicked ? 2.f : 1.f);
					}
				}
				auto Box=[&](float Size,const FLinearColor& Color){Rect(P.X-Size,P.Y-Size,Size*2,Size*2,Color);};
				if (Options.Video.CameraRisers.Contains(I))
				{
					const float Half=FTSAVEventVideo::RiserSide*Scale*.5f;
					Box(Half,Turquoise);
					Box(Half-1.5f,Card);
					if (const auto* Side=Options.Video.OperatorStairs.Find(I))
					{
						using V=FTSAVEventVideo;
						const float Width=V::StairWidth*Scale, Tread=V::Tread*Scale;
						const float DeckY=P.Y+2*Half;
						Rect(P.X-Half,DeckY-Half,Half*2,Half*2,Turquoise);
						Rect(P.X-Half+1.5f,DeckY-Half+1.5f,Half*2-3,Half*2-3,FLinearColor(.04f,.22f,.24f));
						if (bLarge && Half>10) Caption(P.X-7,DeckY-6,TEXT("OP"),FLinearColor::White);
						for (int32 StepIndex=0;StepIndex<V::StairSteps(Options.Video.CameraRisers.FindRef(I));++StepIndex)
						{
							const float Short=Tread-FMath::Min(Tread*.15f,1.f);
							if (!*Side) Rect(P.X-Width*.5f,DeckY+Half+StepIndex*Tread,Width,Short,Turquoise);
							else Rect(*Side==1 ? P.X-Half-(StepIndex+1)*Tread : P.X+Half+StepIndex*Tread,
								DeckY-Width*.5f,Short,Width,Turquoise);
						}
					}
				}
				const int32 Heads=Options.Video.PTZHeads.FindRef(I);
				if (Heads) Box(FTSAVEventVideo::PlateSide*Scale*.5f,Muted);
				if (bActive) Box(R+4,!Problem.IsEmpty() && bPicked ? FLinearColor(1,.18f,.14f) : bPicked ? Turquoise : FLinearColor::White);
				Box(R+2,Layout.CameraConflicts.Contains(I) ? FLinearColor(1,.08f,.04f) : Layout.MovedCameras.Contains(I) ? Gold : Ink);
				Box(R,Blue);
				if (bLarge)
				{
					Caption(P.X-(I>=9 ? 6.4f : 3.3f),P.Y-6.5f,FString::FromInt(I+1),Ink);
					for(int32 Head=0; Head<Heads; ++Head)
						Rect(P.X+(Heads==1 ? -4 : Head ? 1 : -9),P.Y-R-5,8,4,Blue);
				}
			}
			const int32 SelectedLight=ActivePin==EPin::Light ? Selected : INDEX_NONE;
			const int32 HoverLight=HoverPin==EPin::Light ? Hover : INDEX_NONE;
			auto Marker=[&](int32 I)
			{
				if (!Layout.Uplights.IsValidIndex(I)) return;
				const auto& Point=Layout.Uplights[I];
				const auto P=Map.Screen(Point.Position);
				const bool bActive=I==SelectedLight || I==HoverLight;
				if (bExpanded && ActivePin!=EPin::Light)
				{
					Rect(P.X-3,P.Y-3,6,6,Muted);
					return;
				}
				const bool bNumber=bExpanded && (Layout.UplightPitchCm*Scale>30 || bActive);
				const float R=bNumber ? (I>=99 ? 12.f : 10.f) : (bExpanded ? 5.f : 2.5f);
				auto Square=[&](float Radius,FLinearColor Color)
				{
					Rect(P.X-Radius,P.Y-Radius,Radius*2,Radius*2,Color);
				};
				if (bExpanded && ActivePin==EPin::Light && (bActive || bNumber))
				{
					const FVector2f Direction(Point.Outward.Y,-Point.Outward.X);
					const TArray<FVector2f> Ray={P,P+Direction*(R+9)};
					FSlateDrawElement::MakeLines(Out,++Layer,G.ToPaintGeometry(),Ray,ESlateDrawEffect::None,Point.Color,true,3.f);
				}
				if (bActive) Square(R+(bExpanded ? 5 : 3),!Problem.IsEmpty() && I==SelectedLight ?
					FLinearColor(1,.18f,.14f) : I==SelectedLight ? Turquoise : FLinearColor::White);
				Square(R+(Point.bManual ? 2 : 1),Point.bManual ? Gold : Ink);
				Square(R,Point.Color);
				if (bNumber)
				{
					Square(R-2,Ink);
					const FString Number=FString::FromInt(I+1);
					Caption(P.X-3.3f*Number.Len(),P.Y-6.5f,Number,FLinearColor::White);
				}
			};
			for (int32 I=0;I<Layout.Uplights.Num();++I) if (I!=SelectedLight && I!=HoverLight) Marker(I);
			if (HoverLight!=SelectedLight) Marker(HoverLight);
			Marker(SelectedLight);
			return Layer;
		}
	};

	// Build only the visible rows. Large fixture libraries should cost nothing to
	// scroll or search when the user is on another page of the wizard.
	class SFixtureChoices final : public SCompoundWidget
	{
		using FOption=FTSAVEventBuilder::FLightOption;
	public:
		SLATE_BEGIN_ARGS(SFixtureChoices) {}
			SLATE_ARGUMENT(bool,Floor)
			SLATE_ARGUMENT(int32,Current)
			SLATE_ARGUMENT(TFunction<void(int32)>,Pick)
		SLATE_END_ARGS()

		void Construct(const FArguments& Args)
		{
			bFloor=Args._Floor;
			Current=Args._Current;
			Pick=Args._Pick;
			ChildSlot[SNew(SBox).WidthOverride(666).HeightOverride(346)
				[SNew(SBorder).BorderImage(Fill()).BorderBackgroundColor(FLinearColor(.08f,.26f,.32f)).Padding(1.5f)
				[SNew(SBorder).BorderImage(Fill()).BorderBackgroundColor(Ink).Padding(10)
					[SNew(SVerticalBox)
						+SVerticalBox::Slot().AutoHeight()[SNew(SBox).HeightOverride(34)
							[SAssignNew(Search,SSearchBox).DelayChangeNotificationsWhileTyping(false).HintText(FText::FromString(TEXT("Find a brand, model, DMX mode or Show pack")))
								.OnTextChanged(this,&SFixtureChoices::Filter)
								.OnTextCommitted_Lambda([this](const FText& Text,ETextCommit::Type Commit)
								{
									if (Commit!=ETextCommit::OnEnter) return;
									Filter(Text);
									if (!Matches.IsEmpty()) Select(Matches[0]);
								})]]
						+SVerticalBox::Slot().AutoHeight().Padding(3,7)[SAssignNew(Count,STextBlock).ColorAndOpacity(Turquoise).Font(Font(10,true))]
						+SVerticalBox::Slot().FillHeight(1)[SAssignNew(List,SListView<FOption>)
							.ListItemsSource(&Matches).SelectionMode(ESelectionMode::Single)
							.OnGenerateRow(this,&SFixtureChoices::Row)
							.OnMouseButtonClick(this,&SFixtureChoices::Select)]
					]
				]]
			];
			Filter(FText::GetEmpty());
			if (Matches.IsValidIndex(Current)) List->RequestScrollIntoView(Matches[Current]);
		}

		TSharedPtr<SSearchBox> Search;
#if !UE_BUILD_SHIPPING
		bool Review()
		{
			const int32 Initial=Matches.Num();
			Filter(FText::FromString(TEXT("absent-profile-3428714")));
			if (!Matches.IsEmpty()) return false;
			Filter(FText::FromString(TEXT("sHoW pack")));
			if (Matches.Num()!=1134) return false;
			Filter(FText::FromString(TEXT("PXL Chauvet curve 355ch")));
			if (Matches.Num()!=1 || !Matches[0]->Name.Contains(TEXT("Curve 5"))) return false;
			Select(Matches[0]);
			Filter(FText::GetEmpty());
			return Initial==1706 && Matches.Num()==Initial;
		}
#endif
	private:
		void Filter(const FText& Text)
		{
			if (!List || !Count) return;
			TArray<FString> Terms;
			Text.ToString().ToLower().ParseIntoArrayWS(Terms);
			const auto& Source=FTSAVEventBuilder::LightOptions(bFloor);
			Matches.Reset(Source.Num());
			for (const auto& Entry : Source)
				if (!Terms.ContainsByPredicate([&Entry](const FString& Word){return !Entry->Search.Contains(Word,ESearchCase::CaseSensitive);}))
					Matches.Add(Entry);
			Count->SetText(FText::FromString(Matches.IsEmpty() ? FString(TEXT("No matching lights. Try a shorter name.")) :
				FString::Printf(TEXT("%d of %d lights    /    Select a model"),Matches.Num(),Source.Num())));
			List->RequestListRefresh();
			List->ScrollToTop();
		}
		void Select(FOption Item)
		{
			const int32 Index=FTSAVEventBuilder::LightOptions(bFloor).IndexOfByKey(Item);
			if (Index!=INDEX_NONE) Pick(Index);
		}
		TSharedRef<ITableRow> Row(FOption Item,const TSharedRef<STableViewBase>& OwnerTable)
		{
			const auto& Source=FTSAVEventBuilder::LightOptions(bFloor);
			const bool bCurrent=Source.IsValidIndex(Current) && Source[Current]==Item;
			const FString Title=Item->Name.StartsWith(Item->Brand) ? Item->Name : Item->Brand+TEXT("  /  ")+Item->Name;
			const FString Detail=FString::Printf(TEXT("%d ch  /  %s%s%s"),Item->Channels,
				Item->bReview ? TEXT("Preview only  /  ") : Item->bPixels ? TEXT("Pixels only  /  ") : TEXT(""),
				Item->bShowPack ? TEXT("Show pack  /  ") : TEXT(""),*Item->Mode);
			return SNew(STableRow<FOption>,OwnerTable).Padding(FMargin(6,5))
				.ToolTipText(FText::FromString(Title+TEXT("\n")+Detail+TEXT("\n")+Item->Id.ToString()))
				[SNew(SVerticalBox)
					+SVerticalBox::Slot().AutoHeight()[SNew(STextBlock).Text(FText::FromString(Title))
						.Font(Font(11,true)).ColorAndOpacity(bCurrent ? Turquoise : FLinearColor::White).OverflowPolicy(ETextOverflowPolicy::Ellipsis)]
					+SVerticalBox::Slot().AutoHeight().Padding(0,2,0,0)[SNew(STextBlock).Text(FText::FromString(Detail))
						.Font(Font(10)).ColorAndOpacity(Item->bReview ? FLinearColor(1,.55f,.27f) : Muted).OverflowPolicy(ETextOverflowPolicy::Ellipsis)]];
		}
		bool bFloor=false;
		int32 Current=INDEX_NONE;
		TFunction<void(int32)> Pick;
		TArray<FOption> Matches;
		TSharedPtr<SListView<FOption>> List;
		TSharedPtr<STextBlock> Count;
	};

	// Scope requests to one synchronous opening through the regular window manager.
	static TWeakObjectPtr<APlayerController> GuidePlayer;
	static FSimpleDelegate PendingGuide;
	static TWeakPtr<class SEventSetup> ActiveGuide;

	class SEventSetup final : public SCompoundWidget
	{
	public:
		SLATE_BEGIN_ARGS(SEventSetup) {} SLATE_ARGUMENT(UTSAVEventWidget*,Owner) SLATE_END_ARGS()
		void Construct(const FArguments& Args)
		{
			Owner=Args._Owner;
			if (Owner.IsValid() && Owner->GetGameInstance())
			{
				auto* Doc=Owner->GetGameInstance()->GetSubsystem<UTSAVProjectSubsystem>();
				bEditing=Doc && FTSAVEventBuilder::Read(Owner->GetWorld(),Options,bInferred);
				if (!bEditing)
				{
					Options.Video.LeftMap.bMapped=Options.Video.RightMap.bMapped=true;
					Options.Backdrop.bUseCanvasMapping=true;
					Options.Backdrop.CanvasResolution=FIntPoint(1920,1080);
				}
				if (bEditing)
				{
					Session=Doc->PlanSession;
					AngleValues=Options.Audio.JointAnglesDeg;
					bIndividualAngles=!AngleValues.IsEmpty();
				}
			}
#if !UE_BUILD_SHIPPING
			FString RequestedPage;
			if (FApp::IsUnattended() && FParse::Value(FCommandLine::Get(),TEXT("TSAVAdvancedPanel="),RequestedPage))
				for (int I=0; I<UE_ARRAY_COUNT(Pages); ++I) if (RequestedPage.Equals(Pages[I],ESearchCase::IgnoreCase)) { Page=I; Options.bAdvanced=true; }
			if (FApp::IsUnattended())
			{
				Options.bDrape=FParse::Param(FCommandLine::Get(),TEXT("TSAVDrape"));
				Options.Video.bProjection=FParse::Param(FCommandLine::Get(),TEXT("TSAVProjectionSides"));
				if (FParse::Param(FCommandLine::Get(),TEXT("TSAVFlownDrape"))) Options.bDrape=Options.Drape.bFlown=true;
				if (FParse::Param(FCommandLine::Get(),TEXT("TSAVFlownLED")))
				{
					Options.Video.bUseFantekTowers=false;
					Options.Video.bFlown=true;
				}
				Options.Backdrop.bEnabled=FParse::Param(FCommandLine::Get(),TEXT("TSAVBackdrop")) || FParse::Param(FCommandLine::Get(),TEXT("TSAVBackdropCurve"));
				if(FParse::Param(FCommandLine::Get(),TEXT("TSAVBackdropCurve"))) Options.Backdrop.Bend(-4.f,true);
				if(FParse::Param(FCommandLine::Get(),TEXT("TSAVBackdropFaceted")))
				{
					Options.Backdrop.bEnabled=true;
					CurveMode=1;
				}
				if(FParse::Param(FCommandLine::Get(),TEXT("TSAVBackdropFlown")))
				{
					Options.Backdrop.bEnabled=Options.Backdrop.bFlown=true;
					Options.Backdrop.HeaderRig.Picks=3;
				}
				FParse::Value(FCommandLine::Get(),TEXT("TSAVSideOffset="),Options.Video.SideOffsetCm);
				FParse::Value(FCommandLine::Get(),TEXT("TSAVDrapeWidth="),Options.Drape.Width);
				Options.Rig.bPerimeter=FParse::Value(FCommandLine::Get(),TEXT("TSAVUplights="),Options.Rig.UplightCount);
				if (FParse::Param(FCommandLine::Get(),TEXT("TSAVQuickLights"))) {Page=3;Options.bAdvanced=false;}
				Options.FOH.bEnabled=FParse::Param(FCommandLine::Get(),TEXT("TSAVFOHStage"));
			}
#endif
			if (!bEditing && GuidePlayer.IsValid() && Owner.IsValid() && GuidePlayer.Get()==Owner->GetOwningPlayer())
			{
				BeginGuide();
				ActiveGuide=SharedThis(this);
			}
			TSharedRef<SHorizontalBox> Types=SNew(SHorizontalBox);
			for (int I=0; I<4; ++I)
			{
				Types->AddSlot().FillWidth(1).Padding(0,0,6,0)[SNew(SButton).ButtonStyle(TSAVDialog::ButtonStyle()).ContentPadding(FMargin(6,10)).HAlign(HAlign_Center)
					.ButtonColorAndOpacity_Lambda([this,I] { return int(Options.Preset)==I ? FLinearColor(.008f,.175f,.18f) : FLinearColor(.055f,.09f,.135f); })
					.OnClicked_Lambda([this,I] { Options.Preset=static_cast<ETSAVEventPreset>(I); Options.Format=0; Refresh(); return FReply::Handled(); })
					[Label(Names[I],12,FLinearColor::White,true)]];
			}
			auto Formats=SNew(SHorizontalBox);
			for (int I=0; I<FTSAVEventBuilder::FormatCount; ++I)
			{
				Formats->AddSlot().FillWidth(1).Padding(0,0,6,0)[SNew(SButton).ButtonStyle(TSAVDialog::ButtonStyle()).ContentPadding(FMargin(4,8)).HAlign(HAlign_Center)
					.ButtonColorAndOpacity_Lambda([this,I] { return Options.Format==I ? FLinearColor(.008f,.175f,.18f) : Card; })
					.OnClicked_Lambda([this,I] { Options.Format=I; Refresh(); return FReply::Handled(); })
					[SNew(STextBlock).Font(Font(11,true)).ColorAndOpacity(FLinearColor::White)
						.Text_Lambda([this,I]{ return FText::FromString(FTSAVEventBuilder::FormatName(Options.Preset,I)); })]];
			}
			ChildSlot[SNew(SBorder).BorderImage(Fill()).BorderBackgroundColor(FLinearColor(.004f,.009f,.019f,.94f)).Padding(12)
				[SNew(SScaleBox).Stretch(EStretch::ScaleToFit).StretchDirection(EStretchDirection::DownOnly)
				[SNew(SBox).WidthOverride(1140).HeightOverride(775)[SNew(SOverlay)
				+SOverlay::Slot()[SNew(SBorder).BorderImage(Fill()).BorderBackgroundColor(Ink).Padding(26)
					.IsEnabled_Lambda([this]{return !MapHost || MapHost->GetVisibility()==EVisibility::Collapsed;})
					[SNew(SVerticalBox)
					+SVerticalBox::Slot().AutoHeight()[SNew(SHorizontalBox)
						+SHorizontalBox::Slot().AutoWidth().Padding(0,0,6,0)[Action(TEXT("Event calendar"),[this]{Schedule(false);})]
						+SHorizontalBox::Slot().AutoWidth().Padding(0,0,6,0)[Action(TEXT("Crew"),[this]{Schedule(false,TEXT("crew69"));})]
						+SHorizontalBox::Slot().AutoWidth().Padding(0,0,6,0)[Action(TEXT("Join crew server"),[this]{Schedule(false,TEXT("join69"));})]
						+SHorizontalBox::Slot().AutoWidth().Padding(0,0,12,0)[Action(TEXT("Show inventory"),[this]{Schedule(true);})]
						+SHorizontalBox::Slot().FillWidth(1)[SNullWidget::NullWidget]
						+SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0,0,8,0)[Label(TEXT("APP UNITS"),10,Muted,true)]
						+SHorizontalBox::Slot().AutoWidth().Padding(0,0,4,0)[Units(TEXT("Feet / lb"),true)]
						+SHorizontalBox::Slot().AutoWidth().Padding(0,0,20,0)[Units(TEXT("Metric"),false)]
						+SHorizontalBox::Slot().AutoWidth()[Action(TEXT("Open a saved project"),[this] {
							if (Owner.IsValid()) UTSAVProjectBrowserWidget::Open(Owner->GetOwningPlayer(),ETSAVProjectAction::Browse,
								FSimpleDelegate::CreateSP(this,&SEventSetup::Close));
						})]]
					+SVerticalBox::Slot().AutoHeight().Padding(0,8,0,12)[SNew(SHorizontalBox)
						+SHorizontalBox::Slot().FillWidth(1)[Label(bEditing ? TEXT("Edit show") : TEXT("Build your event"),24,FLinearColor::White,true)]
						+SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0,0,12,0)
                        [SNew(SButton).Visibility(bEditing || Guided() ? EVisibility::Collapsed : EVisibility::Visible)
                            .ButtonColorAndOpacity(FLinearColor(.009f,.143f,.305f)).ContentPadding(FMargin(12,7))
                            .OnClicked_Lambda([this]{if(Owner.IsValid()){auto* PC=Owner->GetOwningPlayer(); Close(); TSAVFirstEvent66::Open(PC);}return FReply::Handled();})
                            [Label(TEXT("First event  /  Guided tour"),11,FLinearColor::White,true)]]
                    +SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0,0,5,0)[Mode(false)]
						+SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)[Mode(true)]]
					+SVerticalBox::Slot().AutoHeight()[Tabs()]
					+SVerticalBox::Slot().FillHeight(1)[SNew(SHorizontalBox)
						+SHorizontalBox::Slot().FillWidth(.63f).Padding(0,0,22,0)
						[SAssignNew(Body,SScrollBox)+SScrollBox::Slot()[SNew(SWidgetSwitcher).WidgetIndex_Lambda([this]{ return Page; })
						+SWidgetSwitcher::Slot()[SNew(SVerticalBox)
							+SVerticalBox::Slot().AutoHeight()[Label(TEXT("01    Choose a layout"),14,FLinearColor::White,true)]
							+SVerticalBox::Slot().AutoHeight().Padding(0,10,0,6)[Spotlight(GFormat,Types)]
							+SVerticalBox::Slot().AutoHeight()[Spotlight(GFormat,Formats)]
							+SVerticalBox::Slot().AutoHeight().Padding(0,14,0,0)[Spotlight(GGuests,SNew(SHorizontalBox)
								+SHorizontalBox::Slot().FillWidth(2).Padding(0,0,12,0)[Field(TEXT("Event name"),0,TEXT("Optional"))]
								+SHorizontalBox::Slot().FillWidth(1)[Field(TEXT("Guests  /  1 to 20,000"),1,TEXT("120"))])]
							+SVerticalBox::Slot().AutoHeight().Padding(0,12,0,0)[Spotlight(GSeats,SeatingControls())]
							+SVerticalBox::Slot().AutoHeight().Padding(0,18,0,8)[Label(TEXT("02    Size the space"),14,FLinearColor::White,true)]
							+SVerticalBox::Slot().AutoHeight()[SNew(STextBlock).AutoWrapText(true).Font(Font(11)).ColorAndOpacity(Muted)
								.Text_Lambda([this]{return FText::FromString(Options.RoomImport.Empty() ?
									TEXT("Leave dimensions blank for Auto. Use Stage for decks and Models to import a venue.") :
									TEXT("Using the venue dimensions from Models. Remove that model to use these settings."));})]
							+SVerticalBox::Slot().AutoHeight().Padding(0,8,0,0)[Spotlight(GVenue,SNew(SHorizontalBox).IsEnabled_Lambda([this]{ return Options.RoomImport.Empty(); })
								+SHorizontalBox::Slot().FillWidth(1).Padding(0,0,8,0)[Field(TEXT("Venue width"),2)]
								+SHorizontalBox::Slot().FillWidth(1).Padding(0,0,8,0)[Field(TEXT("Venue depth"),3)]
								+SHorizontalBox::Slot().FillWidth(.75f).VAlign(VAlign_Center)[Check(TEXT("Outdoor"),&Options.bOutdoor)])]
							+SVerticalBox::Slot().AutoHeight().Padding(0,18,0,10)[Label(TEXT("03    Include equipment"),14,FLinearColor::White,true)]
							+SVerticalBox::Slot().AutoHeight()[Spotlight(GInclude,SNew(SHorizontalBox)
								+SHorizontalBox::Slot().FillWidth(1)[Check(TEXT("Stage lighting"),&Options.bLighting)]
								+SHorizontalBox::Slot().FillWidth(1)[Check(TEXT("Side screens"),&Options.bVideo)]
								+SHorizontalBox::Slot().FillWidth(1)[Check(TEXT("LED backdrop"),&Options.Backdrop.bEnabled)]
								+SHorizontalBox::Slot().FillWidth(.55f)[Check(TEXT("Audio"),&Options.bAudio)])]
							+SVerticalBox::Slot().AutoHeight().Padding(0,8,0,0)
								[Check(TEXT("Pre-run cables via stage right  /  XLR, DMX, SDI, Cat6 and power"),&Options.bPreRunCables)]
							+SVerticalBox::Slot().AutoHeight().Padding(0,12,0,0)[SNew(STextBlock).Font(Font(10)).ColorAndOpacity(Turquoise)
								.Text_Lambda([this]{ return FText::FromString(Options.bAdvanced ?
									TEXT("Select a department above to set models, quantities and placement.") :
									TEXT("Choose Video for confidence monitors, cameras and side screens. Use LED backdrop for a center wall.")); })]
						]
						+SWidgetSwitcher::Slot()[AudioPage()]
						+SWidgetSwitcher::Slot()[VideoPage()]
						+SWidgetSwitcher::Slot()[LightingPage()]
						+SWidgetSwitcher::Slot()[DeskPage()]
						+SWidgetSwitcher::Slot()[StagePage()]
						+SWidgetSwitcher::Slot()[SAssignNew(TrussEditor,SBox)[TrussPage()]]
						+SWidgetSwitcher::Slot()[SAssignNew(ModelsEditor,SBox)[ModelsPage()]]
						+SWidgetSwitcher::Slot()[DrapePage()]
						+SWidgetSwitcher::Slot()[BackdropPage()]]]
						+SHorizontalBox::Slot().FillWidth(.37f)[SNew(SBorder).BorderImage(Fill()).BorderBackgroundColor(Card).Padding(16)
							[SNew(SVerticalBox)
							+SVerticalBox::Slot().AutoHeight()[TutorialCard()]
							+SVerticalBox::Slot().AutoHeight()[Label(TEXT("LAYOUT PREVIEW    /    STAGE AT TOP"),10,Turquoise,true)]
							+SVerticalBox::Slot().AutoHeight().Padding(0,8)[SNew(SBox).HeightOverride_Lambda([this]{
								return FOptionalSize(Guided() ? 150.f : Page==9 && Options.Backdrop.bEnabled ? 138.f : 200.f);})[SAssignNew(Plan,SPlan)]]
							+SVerticalBox::Slot().AutoHeight()[SNew(SBox).Visibility_Lambda([this]{
								return !Guided() && Page==9 && Options.Backdrop.bEnabled ? EVisibility::Visible : EVisibility::Collapsed;})
								[SAssignNew(BackdropPreview,SBackdropPreview)]]
							+SVerticalBox::Slot().AutoHeight()[SAssignNew(Summary,STextBlock).ColorAndOpacity(FLinearColor::White).AutoWrapText(true).Font(Font(12))]
							+SVerticalBox::Slot().AutoHeight().Padding(0,10,0,0)[SNew(STextBlock).Visibility_Lambda([this]{return Guided()?EVisibility::Collapsed:EVisibility::Visible;}).Font(Font(10)).ColorAndOpacity(Muted).AutoWrapText(true)
								.Text_Lambda([this]{return FText::FromString(Options.Backdrop.bEnabled ?
									TEXT("Amber marks the LED backdrop. Blue marks side screens. Check rigging and sightlines separately.") :
									TEXT("Teal marks the stage and FOH. Check occupancy, sightlines and structural limits separately."));})]
							]]]
					+SVerticalBox::Slot().AutoHeight().Padding(0,12,0,0)[SNew(SHorizontalBox)
						+SHorizontalBox::Slot().FillWidth(1).VAlign(VAlign_Center).Padding(0,0,12,0)[SAssignNew(Status,STextBlock).Font(Font(11)).AutoWrapText(true)]
						+SHorizontalBox::Slot().AutoWidth().Padding(0,0,10,0)[Action(bEditing || Guided() ? TEXT("Cancel") : TEXT("Start empty"),[this] { Close(); })]
						+SHorizontalBox::Slot().AutoWidth()[Spotlight(GFinish,SAssignNew(BuildButton,SButton).ButtonStyle(TSAVDialog::ButtonStyle()).ContentPadding(FMargin(22,12)).ButtonColorAndOpacity(Turquoise)
							.IsEnabled_Lambda([this] { return bValid && (!Guided() || At(GFinish)); }).OnClicked_Lambda([this] { Build(); return FReply::Handled(); })
							[Label(bEditing ? TEXT("Update show") : TEXT("Build event"),14,Ink,true)])]]
					]]
				+SOverlay::Slot()[SAssignNew(MapHost,SBox).Visibility(EVisibility::Collapsed)]
				]]]];
			Plan->AttachHost(MapHost);
			if (bEditing)
			{
				TGuardValue<bool> Guard(bConverting,true);
				const auto* Doc=Owner->GetGameInstance()->GetSubsystem<UTSAVProjectSubsystem>();
				Fields[0]->SetText(FText::FromString(Doc->GetProjectName()));
				Fields[0]->SetIsReadOnly(true);
				Fields[0]->SetToolTipText(FText::FromString(TEXT("Use Save As to rename your show.")));
				Fields[1]->SetText(FText::FromString(FString::FromInt(Options.Guests)));
				const float Dims[]={Options.RoomWidthCm,Options.RoomDepthCm,Options.StageWidthCm,Options.StageDepthCm};
				for (int32 I=0;I<4;++I)
					if (Dims[I]>0) Fields[I+2]->SetText(FText::FromString(TSAVUnits::Number(Dims[I]/Factor(),6)));
			}
			Refresh();
#if !UE_BUILD_SHIPPING
			if (FApp::IsUnattended() && Options.Backdrop.bFlown && Page==9) bShowBackdropRig=true;
			if (FApp::IsUnattended() && !Plan->Layout.Uplights.IsEmpty() && FParse::Param(FCommandLine::Get(),TEXT("TSAVMapQA")))
				Plan->Review();
			if (FApp::IsUnattended() && FParse::Param(FCommandLine::Get(),TEXT("TSAVCameraMapQA")))
				Plan->ReviewCameras();
			if (FApp::IsUnattended() && FParse::Param(FCommandLine::Get(),TEXT("TSAVConfidenceMapQA")))
			{
				Options.Video.ConfidenceCount=2;
				Options.Video.ConfidenceOutput[1]=1;
				Refresh();
				Plan->ReviewConfidence();
			}
			if (FApp::IsUnattended() && FParse::Param(FCommandLine::Get(),TEXT("TSAVBackdropEditor")))
				FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateSP(this,&SEventSetup::OpenReviewEditor));
			if (FApp::IsUnattended() && FParse::Param(FCommandLine::Get(),TEXT("TSAVWizardUnitsQA")))
			{
				bool bPassed=ReviewUnits();
				for (bool bFloor : {false,true})
				{
					int32 Picked=INDEX_NONE;
					auto Picker=SNew(SFixtureChoices).Floor(bFloor).Current(0).Pick([&Picked](int32 I){Picked=I;});
					const auto& Catalog=FTSAVEventBuilder::LightOptions(bFloor);
					const bool Found=Picker->Review() && Catalog.IsValidIndex(Picked) && Catalog[Picked]->Name.Contains(TEXT("Curve 5"));
					UE_LOG(LogTSAVPrevisRuntime,Display,TEXT("TSAV_STARTUP_SEARCH_%s floor=%d models=%d"),Found?TEXT("PASS"):TEXT("FAIL"),bFloor,Catalog.Num());
					bPassed &= Found;
				}
				UE_LOG(LogTSAVPrevisRuntime,Display,TEXT("TSAV_WIZARD_UNITS_%s ft/m, in/cm, LED, array, preview, embedded tools"),bPassed ? TEXT("PASS") : TEXT("FAIL"));
			}
#endif
		}
#include "UI/TSAVAdvancedGuide67.inl"
	private:
		void SelectPage(int32 Index)
		{
			bShowBackdropRig=false;
			Page=Index;
			if (Body) Body->ScrollToStart();
			Refresh();
		}
		TSharedRef<SWidget> Mode(bool bAdvanced)
		{
			auto Btn=SNew(SButton).ButtonStyle(TSAVDialog::ButtonStyle()).ContentPadding(FMargin(18,10))
				.ButtonColorAndOpacity_Lambda([this,bAdvanced]{ return Options.bAdvanced==bAdvanced ? FLinearColor(.008f,.21f,.21f) : Card; })
				.OnClicked_Lambda([this,bAdvanced]{ ChooseMode(bAdvanced); return FReply::Handled(); })
				[Label(bAdvanced ? TEXT("Advanced start") : TEXT("Quick start"),12,FLinearColor::White,true)];
			if (bAdvanced)
			{
				AdvancedButton=Btn;
				return Spotlight(GStart,Btn);
			}
			return Btn;
		}
		TSharedRef<SWidget> Tabs()
		{
			auto Row=SNew(SHorizontalBox);
			for (int32 I : {0,5,8,9,1,2,3,6,4,7})
				Row->AddSlot().FillWidth(I==9 ? 1.45f : 1.f).Padding(0,0,5,13)[SNew(SButton).ButtonStyle(TSAVDialog::ButtonStyle())
					.Visibility_Lambda([this,I]{ return Options.bAdvanced || I==0 || I==5 || I==7 || I==8 || I==4 || I==2 || I==3 || I==9 ? EVisibility::Visible : EVisibility::Collapsed; })
					.ContentPadding(FMargin(6,10)).HAlign(HAlign_Center)
					.ButtonColorAndOpacity_Lambda([this,I]{return Guided() && Marker(Step).Tab==I ? FLinearColor(.45f,.14f,.012f) : Page==I ? FLinearColor(.008f,.175f,.18f) : Card;})
					.OnClicked_Lambda([this,I]{ChooseTab(I);return FReply::Handled();})
					[Label(Pages[I],11,FLinearColor::White,true)]];
			return Row;
		}
		TSharedRef<SWidget> Line(std::initializer_list<TSharedRef<SWidget>> Cells)
		{
			auto Row=SNew(SHorizontalBox);
			for (const auto& Cell : Cells) Row->AddSlot().FillWidth(1).VAlign(VAlign_Center).Padding(0,0,9,0)[Cell];
			return Row;
		}
		// The model always keeps centimeters (or millimeters for cabinet specifications).
		// Keep unchanged values at full precision when reformatting after a unit switch.
		enum class EMeasure : uint8 { Scalar, Distance, Detail, Cabinet, PanelCm };
		static double MeasureFactor(EMeasure Kind)
		{
			switch (Kind)
			{
			case EMeasure::Distance: return TSAVUnits::ToCm(1.);
			case EMeasure::Detail: return TSAVUnits::ShortCm(1.);
			case EMeasure::Cabinet: return TSAVUnits::Feet() ? 25.4 : 1.;
			case EMeasure::PanelCm: return TSAVUnits::Feet() ? 2.54 : .1;
			default: return 1.;
			}
		}
		static FString MeasureLabel(const FString& Caption, EMeasure Kind)
		{
			if (Kind==EMeasure::Scalar) return Caption;
			const TCHAR* Suffix=Kind==EMeasure::Distance ? TSAVUnits::DistanceUnit() :
				Kind==EMeasure::Detail ? TSAVUnits::DetailUnit() : TSAVUnits::Feet() ? TEXT("in") : TEXT("mm");
			return Caption+TEXT(" (")+Suffix+TEXT(")");
		}
		template<typename T>
		TSharedRef<SWidget> Number(int32 Tab, FString Caption, T* Destination, EMeasure Kind=EMeasure::Scalar)
		{
			TSharedPtr<SEditableTextBox> Edit;
			auto Display=[Destination,Kind]{return TSAVUnits::Number(*Destination/MeasureFactor(Kind),5);};
			const auto LastText=MakeShared<FString>(Display());
			auto Control=SNew(SVerticalBox)
				+SVerticalBox::Slot().AutoHeight().Padding(0,0,0,4)[SNew(STextBlock).Font(Font(10,true)).ColorAndOpacity(Muted).AutoWrapText(true)
					.Text_Lambda([this,Caption,Kind,Destination]{
						if constexpr (std::is_same_v<T,float>)
							if (Destination==&Options.Backdrop.SetbackCm && Options.Backdrop.OnDeck())
								return FText::FromString(MeasureLabel(TEXT("Back edge inset"),Kind));
						return FText::FromString(MeasureLabel(Caption,Kind));})]
				+SVerticalBox::Slot().AutoHeight()[SAssignNew(Edit,STSAVMathText,std::is_integral_v<T> ? ETSAVNumber::Whole : ETSAVNumber::Real)
					.Font(Font(12)).Padding(FMargin(7,6)).SelectAllTextWhenFocused(true)
					.Text(FText::FromString(*LastText))
					.OnTextChanged_Lambda([this](const FText&){ if (Status && !bConverting) Refresh(); })];
			Numbers.Add(FNumberCheck{Tab,Caption,Kind,Edit,[this,Edit,Destination,Kind,LastText]()
			{
				if constexpr (std::is_same_v<T,int32>)
				{
					if (Destination==&Options.Rig.UplightCount && !Options.Rig.bPerimeter) return true;
					if (Destination==&Options.Audio.TiltDeg && Options.Audio.ActivePick()) return true;
				}
				if constexpr (std::is_same_v<T,float>)
				{
					if (Destination==&BendAngle && CurveMode!=1 && CurveMode!=2) return true;
					if (Destination==&Options.Seating.AisleWidthCm && !Options.Seating.bCustom) return true;
					if (Destination==&Options.Backdrop.BottomCm && Options.Backdrop.OnDeck()) return true;
					if ((Destination==&Options.Audio.TopCm && !Options.Audio.bFlown) ||
						(Destination==&Options.Video.BottomCm && !Options.Video.bUseFantekTowers && !Options.Video.bFlown)) return true;
				}
				const FString S=Edit->GetText().ToString().TrimStartAndEnd();
				if (*LastText==S) return true;
				if (S.IsEmpty() || S.Len()>24 || !S.IsNumeric() || S==TEXT("-") || S==TEXT("+") || S==TEXT(".")) return false;
				if constexpr (std::is_integral_v<T>) if (S.Contains(TEXT(".")) || S.Len()>9) return false;
				double V=0;
				if (!LexTryParseString(V,*S) || !FMath::IsFinite(V) || FMath::Abs(V)>1.e12) return false;
				const T Parsed=static_cast<T>(V*MeasureFactor(Kind));
				if (!FMath::IsFinite(static_cast<double>(Parsed))) return false;
				if constexpr (std::is_same_v<T,float>)
				{
					if (Destination==&Options.Backdrop.PanelWidthCm || Destination==&Options.Backdrop.PanelHeightCm)
					{
						if (Parsed<10 || Parsed>300) return false;
						if (*Destination!=Parsed) { Options.Backdrop.Definition.Reset(); Options.Backdrop.bPanelPowerConfirmed=false; }
					}
				}
				if constexpr (std::is_same_v<T,int32>)
				{
					if (Destination==&Options.Backdrop.PanelResolutionX || Destination==&Options.Backdrop.PanelResolutionY)
					{
						if (Parsed<1 || Parsed>8192) return false;
						if (*Destination!=Parsed) Options.Backdrop.Definition.Reset();
					}
				}
				if constexpr (std::is_same_v<T,float>)
					if ((Destination==&Options.Video.PanelWatts || Destination==&Options.Video.PanelPowerFactor ||
						Destination==&Options.Video.CircuitVolts) && *Destination!=Parsed)
						Options.Video.bPanelPowerConfirmed=false;
				*LastText=S;
				*Destination=Parsed;
				return true;
			},[Edit,Display,LastText]()
			{
				*LastText=Display();
				Edit->SetText(FText::FromString(*LastText));
			},Destination});
			return Control;
		}
		TSharedRef<SWidget> Menu(const FString& Caption,TArray<FString> Choices,TFunction<FString()> Current,TFunction<void(int32)> OnPick)
		{
			return SNew(SVerticalBox)
				+SVerticalBox::Slot().AutoHeight().Padding(0,0,0,4)[Label(Caption,10,Muted,true)]
				+SVerticalBox::Slot().AutoHeight()[SNew(SComboButton).ComboButtonStyle(TSAVDialog::ComboStyle()).Method(EPopupMethod::UseCurrentWindow)
					.ButtonStyle(TSAVDialog::ButtonStyle()).ContentPadding(FMargin(9,7))
					.ForegroundColor(FLinearColor::White).ButtonColorAndOpacity(FLinearColor(.058f,.092f,.141f))
					.OnGetMenuContent_Lambda([this,Choices,OnPick]() -> TSharedRef<SWidget>
					{
						auto List=SNew(SScrollBox);
						for (int I=0; I<Choices.Num(); ++I)
							List->AddSlot().Padding(0,1)[Action(Choices[I],[this,I,OnPick]()
							{
								OnPick(I);
								Refresh();
								FSlateApplication::Get().DismissAllMenus();
							})];
						return SNew(SBox).MinDesiredWidth(230).MaxDesiredHeight(275)[List];
					})
					.ButtonContent()[SNew(STextBlock).Font(Font(11,true)).ColorAndOpacity(FLinearColor::White)
						.Text_Lambda([Current]{return FText::FromString(Current());}).AutoWrapText(true)]];
		}
		template<typename T>
		TSharedRef<SWidget> ListField(const FString& Caption,TArray<FString> Choices,T* Destination)
		{
			return Menu(Caption,Choices,[Choices,Destination]{return Choices[static_cast<int32>(*Destination)];},
				[Destination](int32 I){*Destination=static_cast<T>(I);});
		}
		TSharedRef<SWidget> AudioRow(ETSAVAudioKind Kind,const FString& Caption,FString* Id,const FString& Unit,int32* Count)
		{
			TArray<FString> Choices,Ids;
			for (const auto& Model : FTSAVAudioCatalog::All())
				if (Model.Kind==Kind || (Kind==ETSAVAudioKind::Amp && Model.Kind==ETSAVAudioKind::Processor))
				{
					Choices.Add(Model.Label());
					Ids.Add(Model.Id);
				}
			return SNew(SHorizontalBox)
				+SHorizontalBox::Slot().FillWidth(.73f).Padding(0,0,9,0)
				[Menu(Caption,Choices,[Id]
				{
					const FTSAVAudioModel* Model=FTSAVAudioCatalog::Find(*Id);
					return Model ? Model->Label() : FString(TEXT("Choose model"));
				},[Id,Ids](int32 I){*Id=Ids[I];})]
				+SHorizontalBox::Slot().FillWidth(.27f).Padding(0,0,9,0)[Number(1,Unit,Count)];
		}
		TSharedRef<SWidget> Header(const FString& Title,bool* Flag)
		{
			return SNew(SHorizontalBox)
				+SHorizontalBox::Slot().FillWidth(1)[Label(Title,16,FLinearColor::White,true)]
				+SHorizontalBox::Slot().AutoWidth().Padding(0,0,10,0).VAlign(VAlign_Center)[Check(TEXT("Include in event"),Flag)];
		}
		void SyncJoints()
		{
			auto& PA=Options.Audio;
			const int32 Count=PA.bFlown && PA.MainPerSide>1 && PA.MainPerSide<=32 ? PA.MainPerSide-1 : 0;
			PA.JointAnglesDeg.Reset();
			if (!bIndividualAngles || !Count) return;
			while (AngleValues.Num()<Count) AngleValues.Add(FMath::Clamp(PA.SplayDeg,0,15));
			PA.JointAnglesDeg.Append(AngleValues.GetData(),Count);
			if (!JointRows || Count==DisplayedJoints) return;
			JointRows->ClearChildren();
			DisplayedJoints=Count;
			for (int32 First=0;First<Count;First+=4)
			{
				auto Row=SNew(SHorizontalBox);
				JointRows->AddSlot().AutoHeight().Padding(0,3)[Row];
				for (int32 I=First;I<First+4;++I)
				{
					if (I>=Count)
					{
						Row->AddSlot().FillWidth(1)[SNullWidget::NullWidget];
						continue;
					}
					Row->AddSlot().FillWidth(1).Padding(0,0,9,0)[SNew(SVerticalBox)
						+SVerticalBox::Slot().AutoHeight().Padding(0,0,0,3)
							[Label(FString::Printf(TEXT("Box %d to %d (deg)"),I+1,I+2),10)]
						+SVerticalBox::Slot().AutoHeight()[SNew(SNumericEntryBox<float>).EditableTextBoxStyle(TSAVDialog::NumericStyle()).TypeInterface(MakeShared<TSAVCalc::TInterface<float>>())
							.MinValue(0.f).MaxValue(15.f).MinFractionalDigits(0).MaxFractionalDigits(3)
							.Value_Lambda([this,I]{return AngleValues.IsValidIndex(I) ? AngleValues[I] : 0.f;})
							.OnValueCommitted_Lambda([this,I](float Deg,ETextCommit::Type)
							{
								if (AngleValues.IsValidIndex(I) && FMath::IsFinite(Deg))
								{
									AngleValues[I]=FMath::Clamp(Deg,0.f,15.f);
									Refresh();
								}
							})]];
				}
			}
		}
		TSharedRef<SWidget> JointEditor()
		{
			return SNew(SVerticalBox)
				.Visibility_Lambda([this]{return Options.Audio.bFlown && Options.Audio.MainPerSide>1 ? EVisibility::Visible : EVisibility::Collapsed;})
				+SVerticalBox::Slot().AutoHeight()[SNew(SHorizontalBox)
					+SHorizontalBox::Slot().FillWidth(1).VAlign(VAlign_Center)[Check(TEXT("Set each cabinet angle"),&bIndividualAngles)]
					+SHorizontalBox::Slot().AutoWidth().Padding(0,0,9,0)
					[SNew(SBox).Visibility_Lambda([this]{return bIndividualAngles ? EVisibility::Visible : EVisibility::Collapsed;})
						[Action(TEXT("Reset angles to default"),[this]{ AngleValues.Reset(); Refresh(); })]]]
				+SVerticalBox::Slot().AutoHeight()[SNew(SVerticalBox)
					.Visibility_Lambda([this]{return bIndividualAngles ? EVisibility::Visible : EVisibility::Collapsed;})
					+SVerticalBox::Slot().AutoHeight().Padding(0,4)[Label(TEXT("Top to bottom on both hangs. Set 0 to 15 degrees between boxes. Edit a hang in the room to change just that side."),10)]
					+SVerticalBox::Slot().AutoHeight()[SAssignNew(JointRows,SVerticalBox)]
					+SVerticalBox::Slot().AutoHeight().Padding(0,5)[SNew(STextBlock).Font(Font(10,true)).ColorAndOpacity(Turquoise)
						.Text_Lambda([this]
						{
							double Total=Options.Audio.EffectiveTiltDeg();
							for (float Deg:Options.Audio.JointAnglesDeg) Total+=Deg;
							return FText::FromString(FString::Printf(TEXT("Bottom cabinet tilt   %.2f deg   /   85 deg preview limit"),Total));
						})]];
		}
		TSharedRef<SWidget> AudioPage()
		{
			auto& PA=Options.Audio;
			TArray<FString> Holes={TEXT("Auto / use tilt")};
			for (int32 I=1; I<=FTSAVAudioCatalog::PickHoles; ++I)
				Holes.Add(FString::Printf(TEXT("%d%s"),I,I==1 ? TEXT("  Front") : I==7 ? TEXT("  Center") : I==13 ? TEXT("  Rear") : TEXT("")));
			auto Set=[this](bool bLAcoustics)
			{
				auto& Sound=Options.Audio;
				Sound.Main=bLAcoustics ? TEXT("la-kara2") : TEXT("meyer-leopard");
				Sound.Sub=bLAcoustics ? TEXT("la-ks28") : TEXT("meyer-900lfc");
				Sound.Monitor=bLAcoustics ? TEXT("la-x15hiq") : TEXT("meyer-mjf210");
				Sound.Fill=bLAcoustics ? TEXT("la-x8") : TEXT("meyer-ultrax40");
				Sound.Rack=bLAcoustics ? TEXT("la-la12x") : TEXT("meyer-galaxy408");
				Refresh();
			};
			return SNew(SVerticalBox)
				+SVerticalBox::Slot().AutoHeight().Padding(0,0,0,8)[Spotlight(GSound,Header(TEXT("Loudspeakers and racks"),&Options.bAudio))]
				+SVerticalBox::Slot().AutoHeight()[SNew(SVerticalBox).IsEnabled_Lambda([this]{return Options.bAudio;})
					+SVerticalBox::Slot().AutoHeight().Padding(0,2,0,9)[Spotlight(GSound,Line({
						Action(TEXT("Meyer Sound set"),[Set]{Set(false);}),Action(TEXT("L-Acoustics set"),[Set]{Set(true);}),
						SNew(SButton).ButtonStyle(TSAVDialog::ButtonStyle()).ContentPadding(FMargin(9,8))
							.ButtonColorAndOpacity_Lambda([this]{return Options.Audio.bFlown ? FLinearColor(.008f,.175f,.18f) : FLinearColor(.055f,.09f,.135f);})
							.OnClicked_Lambda([this]{Options.Audio.bFlown=!Options.Audio.bFlown;Refresh();return FReply::Handled();})
							[SNew(STextBlock).Font(Font(11,true)).ColorAndOpacity(FLinearColor::White)
								.Text_Lambda([this]{return FText::FromString(Options.Audio.bFlown ? TEXT("Flown  /  switch to ground") : TEXT("Ground  /  switch to flown"));})]}))]
					+SVerticalBox::Slot().AutoHeight().Padding(0,0,0,7)[AudioRow(ETSAVAudioKind::Array,TEXT("Main array"),&PA.Main,TEXT("Per side"),&PA.MainPerSide)]
					+SVerticalBox::Slot().AutoHeight().Padding(0,0,0,7)[Line({
						SNew(SBox).IsEnabled_Lambda([this]{ return Options.Audio.bFlown; })[Number(1,TEXT("Array top"),&PA.TopCm,EMeasure::Distance)],
						Number(1,TEXT("Default splay (deg)"),&PA.SplayDeg),
						SNew(SWidgetSwitcher).WidgetIndex_Lambda([this]{return Options.Audio.ActivePick() ? 1 : 0;})
							+SWidgetSwitcher::Slot()[Number(1,TEXT("Down tilt (deg)"),&PA.TiltDeg)]
							+SWidgetSwitcher::Slot()[SNew(STextBlock).Font(Font(11,true)).ColorAndOpacity(Turquoise)
								.Text_Lambda([this]{return FText::FromString(FString::Printf(TEXT("Pick tilt\n%.2f deg"),Options.Audio.EffectiveTiltDeg()));})]})]
					+SVerticalBox::Slot().AutoHeight().Padding(0,0,0,6)[Line({
						Number(1,TEXT("Toe-in / Z (deg)"),&PA.ToeInDeg),
						SNew(SBox).IsEnabled_Lambda([this]{return Options.Audio.bFlown;})
							[Menu(TEXT("Motors per hang"),{TEXT("1 motor"),TEXT("2 motors")},
								[this]{return FString(Options.Audio.bTwoMotors ? TEXT("2 motors") : TEXT("1 motor"));},
								[this](int32 I){Options.Audio.bTwoMotors=I==1;})],
						SNew(SBox).IsEnabled_Lambda([this]{return Options.Audio.bFlown && !Options.Audio.bTwoMotors;})
							[ListField(TEXT("Fly bracket pick"),Holes,&PA.PickPoint)]})]
					+SVerticalBox::Slot().AutoHeight().Padding(0,0,9,8)[Label(TEXT("Positive toe-in turns both mains inward. Negative turns out. Choose a single pick to preview tilt from cabinet centers. Verify the hang with the manufacturer."),10)]
					+SVerticalBox::Slot().AutoHeight().Padding(0,0,0,8)[JointEditor()]
					+SVerticalBox::Slot().AutoHeight().Padding(0,0,0,7)[AudioRow(ETSAVAudioKind::Sub,TEXT("Subwoofer"),&PA.Sub,TEXT("Per side"),&PA.SubsPerSide)]
					+SVerticalBox::Slot().AutoHeight().Padding(0,0,0,7)[AudioRow(ETSAVAudioKind::Monitor,TEXT("Stage monitor"),&PA.Monitor,TEXT("Total"),&PA.Monitors)]
					+SVerticalBox::Slot().AutoHeight().Padding(0,0,0,7)[AudioRow(ETSAVAudioKind::Fill,TEXT("Front fill"),&PA.Fill,TEXT("Total"),&PA.Fills)]
					+SVerticalBox::Slot().AutoHeight().Padding(0,0,0,9)[Check(TEXT("Rotate front fills 90 degrees on the deck"),&PA.bRotateFills)]
					+SVerticalBox::Slot().AutoHeight().Padding(0,0,0,9)[AudioRow(ETSAVAudioKind::Amp,TEXT("Amplifier or processor"),&PA.Rack,TEXT("Total"),&PA.RackUnits)]
					+SVerticalBox::Slot().AutoHeight()[Label(TEXT("Set any optional count to 0 to omit it. Size amplification separately. Check weights and estimated cabling in Show planner > PA loads."),10)]
				];
		}
		TSharedRef<SWidget> StageControls()
		{
			return FTSAVStageUI::Editor(Options.Stage,[this]{if (Status && !bConverting) Refresh();},[this]{return Dimensions;});
		}
		TSharedRef<SWidget> StagePage()
		{
			return SNew(SVerticalBox)
				+SVerticalBox::Slot().AutoHeight().Padding(0,0,9,10)[Label(TEXT("Configure stage"),16,FLinearColor::White,true)]
				+SVerticalBox::Slot().AutoHeight().Padding(0,0,8,12)[SNew(STextBlock).AutoWrapText(true).Font(Font(11)).ColorAndOpacity(Turquoise)
					.Text_Lambda([this]{return FText::FromString(Options.StageImport.Empty() ?
						(TSAVUnits::Feet() ? TEXT("Leave width and depth blank to fit the event. Use multiples of 4 ft for standard decks.") :
						TEXT("Leave width and depth blank to fit the event. Use multiples of 1.2192 m for standard decks.")) :
						TEXT("Your imported platform replaces the deck system. Remove it in Models to use decks and stairs."));})]
				+SVerticalBox::Slot().AutoHeight()[SNew(SVerticalBox).IsEnabled_Lambda([this]{return Options.StageImport.Empty();})
					+SVerticalBox::Slot().AutoHeight().Padding(0,0,0,14)[Spotlight(GStage,Line({
						Field(TEXT("Stage width"),4),Field(TEXT("Stage depth"),5),Number(5,TEXT("Height, 0 for Auto"),&Options.DeckHeightCm,EMeasure::Detail)}))]
					+SVerticalBox::Slot().AutoHeight()[SAssignNew(StageEditor,SBox)[StageControls()]]
				];
		}
		TSharedRef<SWidget> TrussPage()
		{
			return SNew(SVerticalBox)
				+SVerticalBox::Slot().AutoHeight().Padding(0,0,0,10)[Spotlight(GTruss,Header(TEXT("Global Truss F34"),&Options.bLighting))]
				+SVerticalBox::Slot().AutoHeight().Padding(0,0,0,12)[Label(TEXT("Applies to both lighting positions. Set fixture counts, trim and patch in Lighting. Set either count to 0 for a single position."),11)]
				+SVerticalBox::Slot().AutoHeight()[SNew(SBox).IsEnabled_Lambda([this]{return Options.bLighting;})
					[FTSAVF34Panel::Build(Options.Truss,[this]{if (Status && !bConverting) Refresh();},[this]{return float(Dimensions.X)+140.f;})]];
		}
		TSharedRef<SWidget> ModelsPage()
		{
			return SNew(SVerticalBox)
				+SVerticalBox::Slot().AutoHeight().Padding(0,0,0,9)[Label(TEXT("Import models"),16,FLinearColor::White,true)]
				+SVerticalBox::Slot().AutoHeight().Padding(0,0,0,14)[Label(TEXT("Choose Set room surfaces after importing a venue. Select the finished floor, four inside walls and ceiling. Check columns and other obstructions in 3D."),11)]
				+SVerticalBox::Slot().AutoHeight().Padding(0,0,0,18)[UTSAVModelWidget::Options(Options.RoomImport,false,[this]{if (Status && !bConverting) Refresh();})]
				+SVerticalBox::Slot().AutoHeight()[UTSAVModelWidget::Options(Options.StageImport,true,[this]{if (Status && !bConverting) Refresh();})];
		}
		// A grid edit may pass through "1" while typing "16". Reflow the
		// original shape each time to preserve hand-edited seams and holes.
		void LoadBackdropFields()
		{
			const auto& B=Options.Backdrop;
			BackdropColumns=B.Columns;
			BackdropRows=B.Rows;
			BaseShape=static_cast<const FTSAVLEDShape&>(B);
			const bool bWasConverting=bConverting;
			bConverting=true;
			for (const auto& Entry:Numbers) if (Entry.Tab==9) Entry.RefreshDisplay();
			bConverting=bWasConverting;
		}
		void SizeBackdrop(int Columns,int Rows)
		{
			BackdropColumns=FMath::Clamp(Columns,1,64);
			BackdropRows=FMath::Clamp(Rows,1,64);
			bConverting=true;
			for(const auto& E:Numbers) if(E.Tab==9 && (E.Caption==TEXT("Columns") || E.Caption==TEXT("Rows"))) E.RefreshDisplay();
			bConverting=false;
			Refresh();
		}
		void FitBackdropWidth()
		{
			if (BackdropRows<1 || BackdropRows>64) {Feedback(TEXT("Enter 1 to 64 rows before fitting the screen."),true);return;}
			auto Candidate=Options.Backdrop;
			TArray<FVector2D> Trace;
			int Best=0;
			// Find the largest open, forward-facing span that fits. Do not select
			// a wall that has doubled back behind itself to fit a narrow deck.
			for(int N=1;N<=64;++N)
			{
				if ((CurveMode==1 || CurveMode==2) && FMath::Abs(BendAngle)*(N-(CurveMode==1?1:0))>180) break;
				static_cast<FTSAVLEDShape&>(Candidate)=BaseShape;
				Candidate.Resize(N,BackdropRows);
				if(CurveMode!=3) Candidate.Bend(CurveMode ? BendAngle : 0.f,CurveMode==2);
				const FBox Box=ATSAVLEDWall::MeasureWall(Candidate,Trace);
				if (!Box.IsValid) continue;
				if (Box.GetSize().Y>Dimensions.X+.01) break;
				if (Candidate.OnDeck() && Box.GetSize().X+Candidate.SetbackCm>Dimensions.Y+.01) continue;
				Best=N;
			}
			if (Best>0) SizeBackdrop(Best,BackdropRows);
			else Feedback(TEXT("No active cabinet fits this deck. Check cabinet size, openings and inset."),true);
		}
		void StageBackdropMap(const FTSAVBackdropSpec& Result)
		{
			auto& B=Options.Backdrop;
			if (B.Columns!=Result.Columns || B.Rows!=Result.Rows) return;
			B.bUseCanvasMapping=Result.bUseCanvasMapping;
			B.CanvasPosition=Result.CanvasPosition;
			B.CanvasResolution=Result.CanvasResolution;
			// Refresh rebuilds the current curve from BaseShape. Keep that custom shape intact.
			FTSAVBackdropSpec Next=B;
			static_cast<FTSAVLEDShape&>(Next)=BaseShape;
			Next.Resize(B.Columns,B.Rows);
			Next.CabinetPixelOffsets=Result.CabinetPixelOffsets;
			Next.CabinetDataLinks=Result.CabinetDataLinks;
			BaseShape=Next;
			Refresh();
		}
		void EditBackdropMap()
		{
			if (!Owner.IsValid() || !Options.Backdrop.bEnabled) return;
			FString Reason;
			if (!ReadOptions(Reason)) {Feedback(Reason,true);return;}
			const auto& B=Options.Backdrop;
			if (B.PanelResolutionX<1 || B.PanelResolutionX>8192 || B.PanelResolutionY<1 || B.PanelResolutionY>8192)
			{Feedback(TEXT("Set the panel resolution before mapping."),true);return;}
			TWeakPtr<SEventSetup> Weak=SharedThis(this);
			FTSAVPixelMap::Open(Owner->GetWorld(),B,[Weak](const FTSAVBackdropSpec& Result)
			{
				if (auto Setup=Weak.Pin()) Setup->StageBackdropMap(Result);
			},TEXT("LED backdrop"));
		}
		void OpenBackdropEditor()
		{
			if (!Owner.IsValid()) return;
			TWeakPtr<SEventSetup> Weak=SharedThis(this);
			UTSAVLEDWallConfiguratorWidget::OpenBackdrop(Owner->GetOwningPlayer(),Options.Backdrop,
				[Weak](const FTSAVBackdropSpec& Result)
				{
					if (auto Setup=Weak.Pin())
					{
						Setup->Options.Backdrop=Result;
						Setup->bHasCustomShape=true;
						Setup->CurveMode=3;
						Setup->LoadBackdropFields();
						Setup->Refresh();
					}
				});
		}
#if !UE_BUILD_SHIPPING
		bool OpenReviewEditor(float) {OpenBackdropEditor();return false;}
#endif
		FText BackdropInfo() const
		{
			if(!bValid || !Options.Backdrop.bEnabled) return FText::GetEmpty();
			const auto& B=Options.Backdrop;
			const auto& L=Plan->Layout;
			int32 Count=B.Columns*B.Rows;
			for (auto Style:B.PanelEdgeStyles) if (Style==ETSAVLEDPanelEdgeStyle::Disabled) --Count;
			return FText::FromString(FString::Printf(TEXT("%d cabinets    /    %d x %d px    /    %.2f x %.2f mm pitch\n%s span    /    %s high    /    %.1f kW %s    /    %d circuits"),
				Count,B.Resolution().X,B.Resolution().Y,B.PanelWidthCm*10/B.PanelResolutionX,B.PanelHeightCm*10/B.PanelResolutionY,
				*TSAVUnits::Length(L.BackdropFaceWidthCm),*TSAVUnits::Length(L.BackdropFaceHeightCm),Count*B.PanelWatts*.001f,
				B.bPanelPowerConfirmed ? TEXT("rated") : TEXT("est."),
				FMath::DivideAndRoundUp(Count,B.PanelsPerCircuit)));
		}
		TSharedRef<SWidget> BackdropRigControls()
		{
			return FTSAVF34Panel::Build(Options.Backdrop.HeaderRig,[this]{if (Status && !bConverting) Refresh();},
				[this]{return HeaderSpanCm;},nullptr,true);
		}
		TSharedRef<SWidget> BackdropPage()
		{
			const TArray<FString> Outputs={TEXT("Aux 1"),TEXT("Aux 2"),TEXT("Program"),TEXT("Preview")};
			auto& B=Options.Backdrop;
			BaseShape=B;
			BackdropColumns=B.Columns;
			BackdropRows=B.Rows;
			if (bEditing && B.bEnabled)
			{
				// Keep each cabinet, seam and blank as saved until a new curve is explicitly chosen.
				CurveMode=3;
				bHasCustomShape=true;
			}
			else if(!B.ColumnInternalCurveEnabled.IsEmpty() && B.ColumnInternalCurveEnabled[0]) CurveMode=2;
			const auto WallControls=SNew(SVerticalBox)
				.Visibility_Lambda([this]{return bShowBackdropRig ? EVisibility::Collapsed : EVisibility::Visible;})
				+SVerticalBox::Slot().AutoHeight().Padding(0,0,0,6)[Spotlight(GWall,Header(TEXT("Stage LED backdrop"),&B.bEnabled))]
				+SVerticalBox::Slot().AutoHeight().Padding(0,0,8,10)[SNew(SHorizontalBox)
					+SHorizontalBox::Slot().FillWidth(1).VAlign(VAlign_Center).Padding(0,0,8,0)
						[Label(TEXT("On stage centers the wall at the back edge. Change the Aux still in Video switcher / Inputs."),10)]
					+SHorizontalBox::Slot().AutoWidth()[SNew(SBox).IsEnabled_Lambda([this]{return Options.Backdrop.bEnabled;})
						[Action(TEXT("Pixel map + ports"),[this]{EditBackdropMap();})]]]
				+SVerticalBox::Slot().AutoHeight()[SNew(SVerticalBox).IsEnabled_Lambda([this]{return Options.Backdrop.bEnabled;})
					+SVerticalBox::Slot().AutoHeight().Padding(0,0,0,10)[Line({
						Action(TEXT("Fit stage width"),[this]{FitBackdropWidth();}),
						Action(TEXT("12 x 6"),[this]{SizeBackdrop(12,6);}),
						Action(TEXT("16 x 9"),[this]{SizeBackdrop(16,9);}),
						Action(TEXT("Wide  20 x 5"),[this]{SizeBackdrop(20,5);})})]
					+SVerticalBox::Slot().AutoHeight().Padding(0,0,0,9)[Spotlight(GWall,Line({
						Number(9,TEXT("Columns"),&BackdropColumns),Number(9,TEXT("Rows"),&BackdropRows),
						SNew(SWidgetSwitcher).WidgetIndex_Lambda([this]{return Options.Backdrop.OnDeck() ? 0 : 1;})
							+SWidgetSwitcher::Slot()[SNew(SVerticalBox)
								+SVerticalBox::Slot().AutoHeight().Padding(0,0,0,4)[Label(TEXT("Placement"),10,Muted,true)]
								+SVerticalBox::Slot().AutoHeight()[Action(TEXT("Flush to back"),[this]{
									Options.Backdrop.SetbackCm=0;
									bConverting=true;
									for (const auto& E:Numbers) if (E.Target==&Options.Backdrop.SetbackCm) E.RefreshDisplay();
									bConverting=false;
									Refresh();
								})]]
							+SWidgetSwitcher::Slot()[Number(9,TEXT("Lift above deck"),&B.BottomCm,EMeasure::Distance)],
						Number(9,TEXT("Extra setback"),&B.SetbackCm,EMeasure::Distance)}))]
					+SVerticalBox::Slot().AutoHeight().Padding(0,0,0,9)[Line({
						Spotlight(GWall,Number(9,TEXT("Cabinet width"),&B.PanelWidthCm,EMeasure::PanelCm)),Number(9,TEXT("Cabinet height"),&B.PanelHeightCm,EMeasure::PanelCm),
						Number(9,TEXT("Pixels across"),&B.PanelResolutionX),Number(9,TEXT("Pixels down"),&B.PanelResolutionY)})]
					+SVerticalBox::Slot().AutoHeight().Padding(0,0,0,9)[Spotlight(GWall,Line({
						Menu(TEXT("Support"),{TEXT("On stage"),TEXT("Flown truss"),TEXT("Crank-up towers")},
							[this]()->FString{return Options.Backdrop.bFlown ? TEXT("Flown truss") : Options.Backdrop.bUseFantekTowers ? TEXT("Crank-up towers") : TEXT("On stage");},
							[this](int I){Options.Backdrop.bFlown=I==1;Options.Backdrop.bUseFantekTowers=I==2;}),
						Menu(TEXT("Switcher output"),Outputs,[this]{return Options.Backdrop.Output.ToString();},
							[this,Outputs](int I){Options.Backdrop.Output=FName(*Outputs[I]);}),
						SNew(SVerticalBox)
							+SVerticalBox::Slot().AutoHeight()[Check(TEXT("Show seams"),&B.bShowPanelSeams)]
							+SVerticalBox::Slot().AutoHeight()[SNew(SBox)
								.Visibility_Lambda([this]{return Options.Backdrop.bFlown ? EVisibility::Visible : EVisibility::Collapsed;})
								[Action(TEXT("Truss & motors  >"),[this]{bShowBackdropRig=true;Body->ScrollToStart();})]]}))]
					+SVerticalBox::Slot().AutoHeight()[SNew(SBox).Padding(FMargin(0,0,9,9))
						.Visibility_Lambda([this]{return Options.Backdrop.bFlown || Options.Backdrop.bUseFantekTowers ? EVisibility::Visible : EVisibility::Collapsed;})
						[FTSAVF34Panel::TrussColor(B.HeaderRig.bBlack,[this]{Refresh();})]]
					+SVerticalBox::Slot().AutoHeight().Padding(0,0,0,5)[Line({
						Menu(TEXT("Horizontal shape"),{TEXT("Flat"),TEXT("Faceted"),TEXT("Smooth curve"),TEXT("Custom cabinets")},
							[this]()->FString{return CurveMode==0 ? TEXT("Flat") : CurveMode==1 ? TEXT("Faceted") : CurveMode==2 ? TEXT("Smooth curve") : TEXT("Custom cabinets");},
							[this](int I){if (I==3 && !bHasCustomShape) OpenBackdropEditor(); else CurveMode=I;}),
						SNew(SBox).IsEnabled_Lambda([this]{return CurveMode==1 || CurveMode==2;})[Number(9,TEXT("Degrees per cabinet"),&BendAngle)],
						Number(9,TEXT("Brightness"),&B.EmissiveStrength)})]
					+SVerticalBox::Slot().AutoHeight().Padding(0,0,0,12)[Label(TEXT("Use negative angles to wrap the ends toward the audience. Positive angles push them back. Use 0.5 degree steps."),10)]
					+SVerticalBox::Slot().AutoHeight().Padding(0,0,9,9)[SNew(SBorder).BorderImage(Fill()).BorderBackgroundColor(Card).Padding(11)
						[SNew(STextBlock).Font(Font(11,true)).ColorAndOpacity(Turquoise).AutoWrapText(true).Text_Lambda([this]{return BackdropInfo();})]]
					+SVerticalBox::Slot().AutoHeight()[SNew(SHorizontalBox)
						+SHorizontalBox::Slot().AutoWidth().Padding(0,0,12,0)[SNew(SButton).ButtonStyle(TSAVDialog::ButtonStyle()).ContentPadding(FMargin(15,9)).ButtonColorAndOpacity(Turquoise)
							.OnClicked_Lambda([this]{OpenBackdropEditor();return FReply::Handled();})[Label(TEXT("Full LED editor"),12,Ink,true)]]
						+SHorizontalBox::Slot().FillWidth(1).VAlign(VAlign_Center)[Label(TEXT("Drag over cabinets to blank openings, set angles or curve the panels. Choose Custom cabinets to recall your edits after trying a preset."),10)]]
				];
			return SNew(SVerticalBox)
				+SVerticalBox::Slot().AutoHeight()[WallControls]
				+SVerticalBox::Slot().AutoHeight().Padding(0,0,9,0)[SNew(SVerticalBox)
					.Visibility_Lambda([this]{return bShowBackdropRig ? EVisibility::Visible : EVisibility::Collapsed;})
					+SVerticalBox::Slot().AutoHeight().Padding(0,0,0,6)[SNew(SHorizontalBox)
						+SHorizontalBox::Slot().AutoWidth().Padding(0,0,12,0)[Action(TEXT("<  Back to wall"),[this]{
							bShowBackdropRig=false;Body->ScrollToStart();
						})]
						+SHorizontalBox::Slot().FillWidth(1).VAlign(VAlign_Center)[Label(TEXT("Backdrop truss & motors"),14,FLinearColor::White,true)]]
					+SVerticalBox::Slot().AutoHeight()[SAssignNew(BackdropRigEditor,SBox)[BackdropRigControls()]]];
		}
		TSharedRef<SWidget> CameraMapControls()
		{
			return SNew(SHorizontalBox)
				.Visibility_Lambda([this]{return Options.HasVideo() ? EVisibility::Visible : EVisibility::Collapsed;})
				+SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)[SNew(SBox)
					.IsEnabled_Lambda([this]{return Plan && !Plan->Layout.CameraPositions.IsEmpty();})
					[Action(TEXT("Camera map & risers"),[this]{Plan->OpenMap(EPin::Camera);})]]
				+SHorizontalBox::Slot().AutoWidth().Padding(6,0,0,0)[SNew(SBox)
					.Visibility_Lambda([this]{return Plan && Plan->Layout.CameraPositions.IsEmpty() && !Options.Video.CameraMoves.IsEmpty() ?
						EVisibility::Visible : EVisibility::Collapsed;})
					[Action(TEXT("Reset camera pins"),[this]{Options.Video.CameraMoves.Reset();Refresh();})]]
				+SHorizontalBox::Slot().FillWidth(1).Padding(12,0,0,0).VAlign(VAlign_Center)
					[SNew(STextBlock).AutoWrapText(true).Font(Font(11)).ColorAndOpacity(Turquoise)
					.Text_Lambda([this]{return FText::FromString(Plan ? Plan->Hint(EPin::Camera) : FString());})];
		}
		TSharedRef<SWidget> ScreenType(bool bProjection)
		{
			return SNew(SButton).ButtonStyle(TSAVDialog::ButtonStyle()).ContentPadding(FMargin(8,9)).HAlign(HAlign_Center)
				.ButtonColorAndOpacity_Lambda([this,bProjection]{return Options.bVideo && Options.Video.bProjection==bProjection ?
					FLinearColor(.008f,.21f,.21f) : Card;})
				.OnClicked_Lambda([this,bProjection]{
					Options.bVideo=true;
					Options.Video.bProjection=bProjection;
					Refresh();
					return FReply::Handled();
				})[Label(bProjection ? TEXT("Projection screens") : TEXT("LED walls"),11,FLinearColor::White,true)];
		}
		TSharedRef<SWidget> ProjectionControls()
		{
			auto& P=Options.Video.Projection;
			return SNew(SVerticalBox)
				.Visibility_Lambda([this]{return Options.bVideo && Options.Video.bProjection ? EVisibility::Visible : EVisibility::Collapsed;})
				+SVerticalBox::Slot().AutoHeight().Padding(0,14,0,9)[Label(TEXT("Projection image on floor stands"),13,FLinearColor::White,true)]
				+SVerticalBox::Slot().AutoHeight().Padding(0,0,0,12)[Line({
					Number(2,TEXT("Image width"),&P.Width,EMeasure::Distance),
					Number(2,TEXT("Image height"),&P.Height,EMeasure::Distance),
					Number(2,TEXT("Image bottom"),&Options.Video.ProjectionBottomCm,EMeasure::Distance)})]
				+SVerticalBox::Slot().AutoHeight().Padding(0,0,0,12)[Line({
					ListField(TEXT("Projection"),{TEXT("Front"),TEXT("Rear")},&P.bRear),
					Number(2,TEXT("Lens to screen"),&P.Distance,EMeasure::Distance),
					Check(TEXT("3D throw guides"),&P.bGuide)})]
				+SVerticalBox::Slot().AutoHeight().Padding(0,0,9,10)[SNew(SBorder).BorderImage(Fill()).BorderBackgroundColor(Card).Padding(14)
					[SNew(STextBlock).Font(Font(12,true)).ColorAndOpacity(Turquoise).AutoWrapText(true)
					.Text_Lambda([this]{
						const auto& V=Options.Video;
						const auto& Spec=V.Projection;
						if (!bValid || !Spec.Valid()) return FText::FromString(TEXT("Check the screen size, height and throw below."));
						return FText::FromString(FString::Printf(TEXT("%.2f:1 throw   /   Lens height %s   /   %d x %d px preview"),
							Spec.Distance/Spec.Width,*TSAVUnits::Length(V.ProjectionBottomCm+Spec.Height*.5f),
							Spec.Resolution().X,Spec.Resolution().Y));
					})]]
				+SVerticalBox::Slot().AutoHeight()[Label(TEXT("The blue triangle shows the throw. The layout keeps seating and drape clear. Use Projection after building to adjust lens shifts and the projector model. Verify the mount and lens separately."),11)];
		}
		TSharedRef<SWidget> ConfidenceControls()
		{
			auto& V=Options.Video;
			static constexpr int32 Sizes[]={32,43,50,55,65,75,85};
			TArray<FString> Diagonals;
			for (int32 Inches:Sizes) Diagonals.Add(FString::Printf(TEXT("%d in"),Inches));
			const TArray<FString> Feeds={TEXT("Program"),TEXT("Preview"),TEXT("Aux 1"),TEXT("Aux 2")};
			return SNew(SVerticalBox)
				+SVerticalBox::Slot().AutoHeight()[Line({
					ListField(TEXT("Confidence monitors"),{TEXT("Off"),TEXT("1 display"),TEXT("2 displays")},&V.ConfidenceCount),
					SNew(SBox).IsEnabled_Lambda([this]{return Options.Video.ConfidenceCount>0;})
						[Menu(TEXT("Screen diagonal"),Diagonals,[this]{return FString::Printf(TEXT("%.0f in"),Options.Video.ConfidenceInches);},
							[this](int32 I){Options.Video.ConfidenceInches=Sizes[I];})],
					SNew(SBox).VAlign(VAlign_Bottom).IsEnabled_Lambda([this]{return Plan && !Plan->Layout.ConfidencePositions.IsEmpty();})
						[Action(TEXT("Monitor map"),[this]{Plan->OpenMap(EPin::Confidence);})]})]
				+SVerticalBox::Slot().AutoHeight().Padding(0,8,0,0)[SNew(SVerticalBox)
					.Visibility_Lambda([this]{return Options.Video.ConfidenceCount>0 ? EVisibility::Visible : EVisibility::Collapsed;})
					+SVerticalBox::Slot().AutoHeight()[Line({
						ListField(TEXT("Monitor 1 feed"),Feeds,&V.ConfidenceOutput[0]),
						SNew(SBox).Visibility_Lambda([this]{return Options.Video.ConfidenceCount==2 ? EVisibility::Visible : EVisibility::Collapsed;})
							[ListField(TEXT("Monitor 2 feed"),Feeds,&V.ConfidenceOutput[1])],
						SNew(SBox).VAlign(VAlign_Bottom).IsEnabled_Lambda([this]{return !Options.Video.ConfidenceMoves.IsEmpty();})
							[Action(TEXT("Reset positions"),[this]{Options.Video.ConfidenceMoves.Reset();Refresh();})]})]
					+SVerticalBox::Slot().AutoHeight().Padding(0,6,10,0)[SNew(STextBlock).Font(Font(10)).AutoWrapText(true).ColorAndOpacity(Turquoise)
						.Text_Lambda([this]{return FText::FromString(Plan ? Plan->Hint(EPin::Confidence) : FString());})]];
		}
		void EditSide(bool bLeft)
		{
			if (!Owner.IsValid()) return;
			FString Reason;
			if (!ReadOptions(Reason)) {Feedback(Reason,true);return;}
			const auto& V=Options.Video;
			const int32 Cols=Options.bAdvanced?V.Columns:16, Rows=Options.bAdvanced?V.Rows:9;
			const int32 W=Options.bAdvanced?V.PixelsX:80, H=Options.bAdvanced?V.PixelsY:80;
			if (Cols<1 || Cols>64 || Rows<1 || Rows>64 || W<1 || W>8192 || H<1 || H>8192)
			{ Feedback(TEXT("Set the cabinet grid and panel resolution before mapping."),true);return; }
			const auto Spec=V.SideDraft(bLeft,Options.bAdvanced);
			TWeakPtr<SEventSetup> Weak=SharedThis(this);
			auto Apply=[Weak,bLeft](const FTSAVBackdropSpec& Result)
			{
				if (auto Setup=Weak.Pin())
				{
					auto& Video=Setup->Options.Video;
					(bLeft?Video.LeftMap:Video.RightMap).Read(Result);
					Setup->Refresh();
				}
			};
			FTSAVPixelMap::Open(Owner->GetWorld(),Spec,MoveTemp(Apply),bLeft ? TEXT("Left LED wall") : TEXT("Right LED wall"));
		}
		TSharedRef<SWidget> PatchRow(bool bLeft)
		{
			return SNew(SHorizontalBox).Visibility_Lambda([this,bLeft]{
				const auto& V=Options.Video;
				return !Options.bVideo || V.bProjection || V.Placement==(bLeft?ETSAVWallPlacement::HouseRight:ETSAVWallPlacement::HouseLeft)
					? EVisibility::Collapsed:EVisibility::Visible;})
				+SHorizontalBox::Slot().FillWidth(1).VAlign(VAlign_Center).Padding(0,0,4,7)
					[SNew(STextBlock).Font(Font(10)).ColorAndOpacity(Turquoise).AutoWrapText(true)
						.Text_Lambda([this,bLeft]{
							const auto& V=Options.Video;
							const auto& Map=bLeft?V.LeftMap:V.RightMap;
							const FString Side=bLeft?TEXT("Left LED"):TEXT("Right LED");
							if (!Map.bMapped) return FText::FromString(Side+TEXT("   /   Fit input"));
							const auto Size=Map.Grid!=FIntPoint::ZeroValue?Map.Canvas:!Options.bAdvanced?FIntPoint(1280,720):
								FIntPoint(FMath::Max(1920,V.Columns*V.PixelsX),FMath::Max(1080,V.Rows*V.PixelsY));
							return FText::FromString(FString::Printf(TEXT("%s   /   %d x %d   +%d, %d"),*Side,Size.X,Size.Y,Map.Position.X,Map.Position.Y));
						})]
				+SHorizontalBox::Slot().AutoWidth().Padding(0,0,9,7)[Action(TEXT("Pixel map + ports"),[this,bLeft]{EditSide(bLeft);})];
		}
		TSharedRef<SWidget> VideoPage()
		{
			auto& Wall=Options.Video;
			return SNew(SVerticalBox)
				+SVerticalBox::Slot().AutoHeight().Padding(0,0,0,9)[Spotlight(GSides,Header(TEXT("Side screens"),&Options.bVideo))]
				+SVerticalBox::Slot().AutoHeight().Padding(0,0,0,12)[CameraMapControls()]
				+SVerticalBox::Slot().AutoHeight().Padding(0,0,0,12)[ConfidenceControls()]
				+SVerticalBox::Slot().AutoHeight().Padding(0,0,0,10)[Spotlight(GSides,Line({
					ScreenType(false),ScreenType(true),SNew(SBox).IsEnabled_Lambda([this]{return Options.bVideo;})
						[ListField(TEXT("Screen placement"),{TEXT("Both sides"),TEXT("House left"),TEXT("House right")},&Wall.Placement)]}))]
				+SVerticalBox::Slot().AutoHeight().Padding(0,0,0,10)[Label(TEXT("The gap moves each screen outward from the stage, beyond the PA and stairs. Side screens follow Program. Use LED backdrop for the independent center screen."),11)]
				+SVerticalBox::Slot().AutoHeight().Padding(0,0,0,14)[Line({
					SNew(SBox).IsEnabled_Lambda([this]{return Options.bVideo;})[Number(2,TEXT("Extra gap per side"),&Wall.SideOffsetCm,EMeasure::Distance)],
					SNew(SBox).IsEnabled_Lambda([this]{return Options.HasVideo();})[Spotlight(GCameras,Number(2,TEXT("Camera positions (1 to 12)"),&Wall.Cameras))],
					SNew(SBox).VAlign(VAlign_Bottom)[Action(TEXT("LED backdrop  >"),[this]{SelectPage(9);})]})]
				+SVerticalBox::Slot().AutoHeight()[SNew(STextBlock).AutoWrapText(true).Font(Font(11)).ColorAndOpacity(Turquoise)
					.Visibility_Lambda([this]{return Options.bAdvanced?EVisibility::Collapsed:EVisibility::Visible;})
					.Text(FText::FromString(TEXT("Set up to 12 feeds in Camera map & risers. Each additional PTZ head uses one feed. Choose Advanced start for cabinet specs, support and power.")))]
				+SVerticalBox::Slot().AutoHeight()[ProjectionControls()]
				+SVerticalBox::Slot().AutoHeight()[PatchRow(true)]
				+SVerticalBox::Slot().AutoHeight()[PatchRow(false)]
				+SVerticalBox::Slot().AutoHeight().Padding(0,8,9,0)[SNew(SBox)
					.Visibility_Lambda([this]{return !Options.bAdvanced && Options.bVideo && !Options.Video.bProjection ? EVisibility::Visible : EVisibility::Collapsed;})
					[FTSAVF34Panel::TrussColor(Wall.bBlackFlownTruss,[this]{Refresh();})]]
				+SVerticalBox::Slot().AutoHeight()[SNew(SVerticalBox).IsEnabled_Lambda([this]{return Options.bVideo;})
					.Visibility_Lambda([this]{return Options.bAdvanced && !Options.Video.bProjection ? EVisibility::Visible : EVisibility::Collapsed;})
					+SVerticalBox::Slot().AutoHeight().Padding(0,0,9,12)[SNew(SBox)
						.Visibility_Lambda([this]{return Options.Video.bUseFantekTowers || Options.Video.bFlown ? EVisibility::Visible : EVisibility::Collapsed;})
						[Number(2,TEXT("Bottom above floor"),&Wall.BottomCm,EMeasure::Distance)]]
					+SVerticalBox::Slot().AutoHeight().Padding(0,0,0,9)[Label(TEXT("One LED cabinet"),13,FLinearColor::White,true)]
					+SVerticalBox::Slot().AutoHeight().Padding(0,0,0,17)[Line({
						Number(2,TEXT("Width"),&Wall.WidthMm,EMeasure::Cabinet),Number(2,TEXT("Height"),&Wall.HeightMm,EMeasure::Cabinet),
						Number(2,TEXT("Pixels across"),&Wall.PixelsX),Number(2,TEXT("Pixels down"),&Wall.PixelsY)})]
					+SVerticalBox::Slot().AutoHeight().Padding(0,0,0,8)[Label(TEXT("Cabinets per wall"),13,FLinearColor::White,true)]
					+SVerticalBox::Slot().AutoHeight().Padding(0,0,0,16)[Line({
						Number(2,TEXT("Columns"),&Wall.Columns),Number(2,TEXT("Rows"),&Wall.Rows),Check(TEXT("Show seams"),&Wall.bShowSeams)})]
					+SVerticalBox::Slot().AutoHeight().Padding(0,0,0,6)[Menu(TEXT("Wall support"),
						{TEXT("Fantek crank-up towers + truss"),TEXT("Flown truss"),TEXT("Ground support preview")},
						[this]()->FString{return Options.Video.bFlown ? TEXT("Flown truss") : Options.Video.bUseFantekTowers ?
							TEXT("Fantek crank-up towers + truss") : TEXT("Ground support preview");},
						[this](int32 Index){Options.Video.bUseFantekTowers=Index==0;Options.Video.bFlown=Index==1;})]
					+SVerticalBox::Slot().AutoHeight()[SNew(SBox).Padding(FMargin(0,0,9,8))
						.Visibility_Lambda([this]{return Options.Video.bFlown || Options.Video.bUseFantekTowers ? EVisibility::Visible : EVisibility::Collapsed;})
						[FTSAVF34Panel::TrussColor(Wall.bBlackFlownTruss,[this]{Refresh();})]]
					+SVerticalBox::Slot().AutoHeight().Padding(0,0,9,10)[SNew(STextBlock).Font(Font(10)).ColorAndOpacity(Muted).AutoWrapText(true)
						.Text_Lambda([this]{
							const auto& V=Options.Video;
							if (V.bFlown) return FText::FromString(TEXT("Flown header with one fly bar, sling and shackle per active column. Confirm picks and capacities separately."));
							if (!V.bUseFantekTowers) return FText::FromString(TEXT("Ground support preview only. The wall starts on the floor without a support frame."));
							return FText::FromString(V.BottomCm+V.HeightMm*.1f*V.Rows>745 ?
								TEXT("Above the tower height preview. Lower the wall or reduce the number of rows. Verify loads and mounting separately.") :
								TEXT("Tower placement is a visual reference. Check lift rating, footprint, mounting and loads before use."));
						})]
					+SVerticalBox::Slot().AutoHeight().Padding(0,0,0,8)[Label(TEXT("Panel power and circuits"),13,FLinearColor::White,true)]
					+SVerticalBox::Slot().AutoHeight().Padding(0,0,0,9)[Line({
						Number(2,TEXT("Max W / panel"),&Wall.PanelWatts),Number(2,TEXT("Power factor"),&Wall.PanelPowerFactor),
						Number(2,TEXT("Volts"),&Wall.CircuitVolts),Number(2,TEXT("Panels / circuit"),&Wall.PanelsPerCircuit)})]
					+SVerticalBox::Slot().AutoHeight().Padding(0,0,0,10)[Check(TEXT("I checked the power values against the equipment ratings"),&Wall.bPanelPowerConfirmed)]
					+SVerticalBox::Slot().AutoHeight().Padding(0,0,9,12)[SNew(SBorder).BorderImage(Fill()).BorderBackgroundColor(Card).Padding(14)
						[SNew(STextBlock).Font(Font(12,true)).ColorAndOpacity(Turquoise).AutoWrapText(true)
						.Text_Lambda([this]
						{
							const auto& V=Options.Video;
							if (!Options.bVideo) return FText::FromString(TEXT("Side screens are off. Select Include in event to add them."));
							if (!bValid) return FText::FromString(TEXT("Check the values below to calculate the wall."));
							const int32 Panels=V.Columns*V.Rows;
							const int32 Circuits=(Panels+V.PanelsPerCircuit-1)/V.PanelsPerCircuit;
							const float Amps=V.PanelWatts/(V.CircuitVolts*V.PanelPowerFactor);
							return FText::FromString(FString::Printf(TEXT("%d panels per wall   /   %d panels total\n%.3f x %.3f %s   /   %d x %d px   /   %.4f x %.4f %s pitch\n%s   /   %.2f kW per wall   /   %d circuits per wall\n%.2f A on the fullest circuit   /   %.2f A on the last"),
								V.Columns*V.Rows,V.Columns*V.Rows*(Plan->Layout.ScreenCount-int32(Options.Backdrop.bEnabled)),TSAVUnits::ToDisplay(V.WidthMm*V.Columns*.1),TSAVUnits::ToDisplay(V.HeightMm*V.Rows*.1),TSAVUnits::DistanceUnit(),
								V.PixelsX*V.Columns,V.PixelsY*V.Rows,V.WidthMm/V.PixelsX/MeasureFactor(EMeasure::Cabinet),
								V.HeightMm/V.PixelsY/MeasureFactor(EMeasure::Cabinet),TSAVUnits::Feet()?TEXT("in"):TEXT("mm"),
								V.bPanelPowerConfirmed ? TEXT("Entered ratings") : TEXT("Estimates"),Panels*V.PanelWatts*.001f,Circuits,
								FMath::Min(Panels,V.PanelsPerCircuit)*Amps,(Panels-(Circuits-1)*V.PanelsPerCircuit)*Amps));
						})]]
					+SVerticalBox::Slot().AutoHeight()[Label(TEXT("The wall follows Program. Camera 1 starts live. Camera 2 starts on Preview when present. Use LED wall to adjust panels after placement."),11)]
				];
		}
		TSharedRef<SWidget> FixtureField(const FString& Caption,int32* Index,bool bFloor=false)
		{
			auto Combo=SNew(SComboButton).ComboButtonStyle(TSAVDialog::ComboStyle()).Method(EPopupMethod::UseCurrentWindow)
				.ButtonStyle(TSAVDialog::ButtonStyle()).ContentPadding(FMargin(9,7))
				.ForegroundColor(FLinearColor::White).ButtonColorAndOpacity(FLinearColor(.058f,.092f,.141f))
				.ButtonContent()[SNew(STextBlock).Font(Font(11,true)).ColorAndOpacity(FLinearColor::White)
					.Text_Lambda([Index,bFloor]
					{
						const auto& OptionsList=FTSAVEventBuilder::LightOptions(bFloor);
						if (!OptionsList.IsValidIndex(*Index)) return FText::FromString(TEXT("Choose a light"));
						const auto& Choice=*OptionsList[*Index];
						return FText::FromString(FString::Printf(TEXT("%s  /  %d ch"),*Choice.Name,Choice.Channels));
					}).OverflowPolicy(ETextOverflowPolicy::Ellipsis)];
			TWeakPtr<SComboButton> Button=Combo;
			Combo->SetOnGetMenuContent(FOnGetContent::CreateLambda([this,Button,Index,bFloor]() -> TSharedRef<SWidget>
			{
				auto MenuBody=SNew(SFixtureChoices).Floor(bFloor).Current(*Index)
					.Pick([this,Button,Index](int32 Selected)
					{
						*Index=Selected;
						Refresh();
						if (auto Open=Button.Pin()) Open->SetIsOpen(false);
					});
				if (auto Open=Button.Pin()) Open->SetMenuContentWidgetToFocus(MenuBody->Search);
#if !UE_BUILD_SHIPPING
				FString Query;
				if (FApp::IsUnattended() && FParse::Value(FCommandLine::Get(),TEXT("TSAVStartupSearch="),Query))
					MenuBody->Search->SetText(FText::FromString(Query));
#endif
				return MenuBody;
			}));
#if !UE_BUILD_SHIPPING
			if (Index==&Options.Rig.FrontModel && FApp::IsUnattended() && FParse::Param(FCommandLine::Get(),TEXT("TSAVOpenLightList")))
				RegisterActiveTimer(.05f,FWidgetActiveTimerDelegate::CreateLambda([Button](double,float)
				{
					if (auto Open=Button.Pin()) Open->SetIsOpen(true);
					return EActiveTimerReturnType::Stop;
				}));
#endif
			return SNew(SVerticalBox)
				+SVerticalBox::Slot().AutoHeight().Padding(0,0,0,4)[Label(Caption,10,Muted,true)]
				+SVerticalBox::Slot().AutoHeight()[Combo];
		}

		TSharedRef<SWidget> LightingPage()
		{
			auto& Rig=Options.Rig;
			return SNew(SVerticalBox)
				+SVerticalBox::Slot().AutoHeight().Padding(0,0,0,8)[Header(TEXT("Lighting and DMX patch"),&Options.bLighting)]
				+SVerticalBox::Slot().AutoHeight()[SNew(SVerticalBox).IsEnabled_Lambda([this]{return Options.bLighting;})
					+SVerticalBox::Slot().AutoHeight().Padding(0,0,0,12)[SNew(SBox)
						.Visibility_Lambda([this]{return Options.bAdvanced ? EVisibility::Collapsed : EVisibility::Visible;})
						[Label(TEXT("Quick start sizes the stage lighting automatically. Use Advanced start to customize the truss fixtures, trim and DMX patch."),11)]]
					+SVerticalBox::Slot().AutoHeight()[SNew(SVerticalBox)
						.Visibility_Lambda([this]{return Options.bAdvanced ? EVisibility::Visible : EVisibility::Collapsed;})
					+SVerticalBox::Slot().AutoHeight().Padding(0,0,0,7)[SNew(SHorizontalBox)
						+SHorizontalBox::Slot().FillWidth(2).Padding(0,0,9,0)[FixtureField(TEXT("Front truss"),&Rig.FrontModel)]
						+SHorizontalBox::Slot().FillWidth(1).Padding(0,0,9,0)[Spotlight(GLights,Number(3,TEXT("Front lights"),&Rig.Front))]]
					+SVerticalBox::Slot().AutoHeight().Padding(0,0,0,7)[SNew(SHorizontalBox)
						+SHorizontalBox::Slot().FillWidth(2).Padding(0,0,9,0)[FixtureField(TEXT("Upstage truss"),&Rig.RearModel)]
						+SHorizontalBox::Slot().FillWidth(1).Padding(0,0,9,0)[Spotlight(GLights,Number(3,TEXT("Back lights"),&Rig.Rear))]]
					+SVerticalBox::Slot().AutoHeight().Padding(0,0,0,7)[Line({
						ListField(TEXT("Starting colors"),{TEXT("Follow event"),TEXT("Daylight"),TEXT("Amber"),TEXT("Indigo"),TEXT("Cyan and pink")},&Rig.Look),
						Number(3,TEXT("Relative brightness (%)"),&Rig.LevelPercent)})]
					+SVerticalBox::Slot().AutoHeight().Padding(0,0,0,7)[Line({
						Number(3,TEXT("Trim from floor"),&Rig.TrimCm,EMeasure::Distance),Number(3,TEXT("Start universe"),&Rig.StartUniverse),
						Number(3,TEXT("Start address"),&Rig.StartAddress)})]]
					+SVerticalBox::Slot().AutoHeight().Padding(0,0,0,6)[SNew(SHorizontalBox)
						+SHorizontalBox::Slot().FillWidth(1).VAlign(VAlign_Center)[Spotlight(GPerimeter,Check(TEXT("Room perimeter uplights"),&Rig.bPerimeter))]
						+SHorizontalBox::Slot().AutoWidth().Padding(0,0,9,0)[SNew(SButton).ButtonStyle(TSAVDialog::ButtonStyle())
							.ContentPadding(FMargin(12,7)).ButtonColorAndOpacity(Turquoise)
							.IsEnabled_Lambda([this]{return Plan && !Plan->Layout.Uplights.IsEmpty();})
							.OnClicked_Lambda([this]{Plan->OpenMap();return FReply::Handled();})[Label(TEXT("Edit uplight map"),11,Ink,true)]]]
					+SVerticalBox::Slot().AutoHeight()[SNew(SBox).IsEnabled_Lambda([this] {return Options.Rig.bPerimeter;})[
						SNew(SHorizontalBox)
							+SHorizontalBox::Slot().FillWidth(.48f).Padding(0,0,9,0)[FixtureField(TEXT("Floor fixture"),&Rig.UplightModel,true)]
							+SHorizontalBox::Slot().FillWidth(.22f).Padding(0,0,9,0)[Spotlight(GPerimeter,Number(3,TEXT("Total (1 - 128)"),&Rig.UplightCount))]
							+SHorizontalBox::Slot().FillWidth(.30f).Padding(0,0,9,0)[ListField(TEXT("Uplight color"),{TEXT("Match look"),TEXT("Warm white"),TEXT("Cyan"),TEXT("Violet"),TEXT("Pink"),TEXT("White")},&Rig.UplightColor)]]]
					+SVerticalBox::Slot().AutoHeight().Padding(0,8,9,6)
						[SNew(STextBlock).Font(Font(11)).ColorAndOpacity(Muted).AutoWrapText(true)
							.Text_Lambda([this]{return FText::FromString(Plan && !Plan->Layout.Uplights.IsEmpty() ? Plan->Hint() :
								Options.bAdvanced ? TEXT("Enable perimeter uplights to drag them on the map. Set both truss counts to 0 for uplights only.") :
								TEXT("Enable room perimeter uplights. Drag a light on the preview or open the numbered map."));})]
					+SVerticalBox::Slot().AutoHeight()[Label(FString::Printf(TEXT("Search %d lights in any fixture menu. Fixtures roll to the next universe at channel 512."),FTSAVEventBuilder::LightModelCount()),11,Turquoise)]
				];
		}
		TSharedRef<SWidget> DrapePage()
		{
			return SNew(SVerticalBox)
				+SVerticalBox::Slot().AutoHeight().Padding(0,0,0,12)[Spotlight(GDrape,Header(TEXT("Pipe and drape"),&Options.bDrape))]
				+SVerticalBox::Slot().AutoHeight().Padding(0,0,0,14)[Label(TEXT("Choose Include in event to hang fabric behind the stage. Leave it off for a clear view of the venue."),11)]
				+SVerticalBox::Slot().AutoHeight()[SNew(SBox).IsEnabled_Lambda([this]{return Options.bDrape;})
					[FTSAVDrapeUI::Editor(Options.Drape,[this]{if (Status && !bConverting) Refresh();},[this]{return float(Dimensions.X);})]];
		}
		TSharedRef<SWidget> FOHControls()
		{
			return FTSAVFOHUI::Editor(Options.FOH,[this]{if (Status && !bConverting) Refresh();});
		}
		TSharedRef<SWidget> DeskPage()
		{
			return SNew(SVerticalBox)
				+SVerticalBox::Slot().AutoHeight().Padding(0,0,0,10)[Label(TEXT("Front of house"),16,FLinearColor::White,true)]
				+SVerticalBox::Slot().AutoHeight().Padding(0,0,0,16)[Label(TEXT("Choose a position as you face the stage. Tables form one row with the video switcher in the center. The platform widens as you add tables."),11)]
				+SVerticalBox::Slot().AutoHeight().Padding(0,0,0,12)[Spotlight(GDesk,Line({
					ListField(TEXT("Mix position"),{TEXT("Rear center"),TEXT("House left"),TEXT("House right")},&Options.Desk),
					Number(4,TEXT("Extra space behind desk"),&Options.ExtraRearCm,EMeasure::Distance)}))]
				+SVerticalBox::Slot().AutoHeight().Padding(0,6,0,8)[SNew(SBox).IsEnabled_Lambda([this]{return Options.HasVideo();})
					[Check(TEXT("Keep automatic Camera 1 centered when a side desk leaves room"),&Options.bCenterWideShot)]]
				+SVerticalBox::Slot().AutoHeight().Padding(0,6,0,9)[CameraMapControls()]
				+SVerticalBox::Slot().AutoHeight().Padding(0,12,0,8)[SAssignNew(DeskEditor,SBox)[FOHControls()]]
				+SVerticalBox::Slot().AutoHeight().Padding(0,6,0,17)[Label(TEXT("Auto room dimensions include the platform and stairs. Camera risers are independent of the FOH platform. Check clearance in Top view."),11)]
				+SVerticalBox::Slot().AutoHeight().Padding(0,0,0,12)[Label(TEXT("Sightlines"),14,FLinearColor::White,true)]
				+SVerticalBox::Slot().AutoHeight().Padding(0,0,0,12)[SNew(SBox)
					.IsEnabled_Lambda([this]{return Options.Preset!=ETSAVEventPreset::Concert || Options.Format!=0;})
					[Spotlight(GPeople,Check(TEXT("Show seated guests"),&Options.bSeatedGuests))]]
				+SVerticalBox::Slot().AutoHeight()[Label(TEXT("Standing layouts always show the audience. Large events use simplified seating and people."),11)];
		}
		TSharedRef<SWidget> Units(const FString& Name, bool Feet)
		{
			return SNew(SButton).ButtonStyle(TSAVDialog::ButtonStyle()).ContentPadding(FMargin(12,8))
				.ButtonColorAndOpacity_Lambda([Feet] { return TSAVUnits::Feet()==Feet ? FLinearColor(.008f,.175f,.18f) : FLinearColor(.055f,.09f,.135f); })
				.OnClicked_Lambda([this,Feet]{ ChangeUnits(Feet); return FReply::Handled(); })[Label(Name,11,FLinearColor::White,true)];
		}
		void Schedule(bool Inventory, FName Focus=NAME_None)
		{
			if (Owner.IsValid() && Owner->GetGameInstance())
				if(auto* Planner=Owner->GetGameInstance()->GetSubsystem<UTSAVPlanningSubsystem>())
					Status->SetText(FText::FromString(Planner->OpenSchedule(Inventory,Focus)));
		}
		TSharedRef<SWidget> Action(const FString& Name,TFunction<void()> Call)
		{
			return SNew(SButton).ButtonStyle(TSAVDialog::ButtonStyle()).ContentPadding(FMargin(12,8)).ButtonColorAndOpacity(FLinearColor(.06f,.1f,.15f))
				.OnClicked_Lambda([Call]{ Call(); return FReply::Handled(); })[Label(Name,11,FLinearColor::White,true)];
		}
		TSharedRef<SWidget> Check(const FString& Name,bool* Flag)
		{
			return SNew(SCheckBox).IsChecked_Lambda([Flag] { return *Flag ? ECheckBoxState::Checked : ECheckBoxState::Unchecked; })
				.OnCheckStateChanged_Lambda([this,Flag](ECheckBoxState State){ *Flag=State==ECheckBoxState::Checked; Refresh(); })
				[Label(Name,11,FLinearColor::White)];
		}
		TSharedRef<SWidget> SeatingControls()
		{
			auto& Seats=Options.Seating;
			return SNew(SVerticalBox)
				+SVerticalBox::Slot().AutoHeight().Padding(0,0,0,7)
					[Check(TEXT("Custom seating   /   Start with a clear floor"),&Seats.bManual)]
				+SVerticalBox::Slot().AutoHeight()
					[SNew(SBox).Visibility_Lambda([this]{return Options.Seating.bManual ? EVisibility::Visible : EVisibility::Collapsed;})
					[Label(TEXT("Replaces generated rows. Pick surfaces or place furniture in the viewer after building. Existing custom sections stay in place."),10)]]
				+SVerticalBox::Slot().AutoHeight()[SNew(SHorizontalBox)
					.Visibility_Lambda([this]{return Options.Seating.bManual ? EVisibility::Collapsed : EVisibility::Visible;})
					+SHorizontalBox::Slot().AutoWidth()[Check(TEXT("Customize seating blocks"),&Seats.bCustom)]
					+SHorizontalBox::Slot().FillWidth(1).Padding(12,0,9,0).VAlign(VAlign_Center).HAlign(HAlign_Right)
						[SNew(STextBlock).Font(Font(10)).ColorAndOpacity(Turquoise).Text_Lambda([this]
						{
							if (!Plan || !bValid) return FText::GetEmpty();
							const auto& L=Plan->Layout;
							const TCHAR* Unit=L.Seating==ETSAVEventPiece::Audience ? (L.Columns==1 ? TEXT("person") : TEXT("people")) :
								FTSAVEventBuilder::SeatsPerTable(L.Seating)>1 ? (L.Columns==1 ? TEXT("table") : TEXT("tables")) :
								(L.Columns==1 ? TEXT("chair") : TEXT("chairs"));
							return FText::FromString(FString::Printf(TEXT("%d %s across   /   %d row%s total"),L.Columns,Unit,L.Rows,L.Rows==1 ? TEXT("") : TEXT("s")));
						})]]
				+SVerticalBox::Slot().AutoHeight().Padding(0,8,0,0)[SNew(SVerticalBox)
					.Visibility_Lambda([this]{return Options.Seating.bCustom && !Options.Seating.bManual ? EVisibility::Visible : EVisibility::Collapsed;})
					+SVerticalBox::Slot().AutoHeight()[Line({
						Number(0,TEXT("Max per row in a block"),&Seats.MaxAcross),
						Number(0,TEXT("Rows per block"),&Seats.RowsPerBlock),
						Number(0,TEXT("Aisle width"),&Seats.AisleWidthCm,EMeasure::Distance)})]
					+SVerticalBox::Slot().AutoHeight().Padding(0,6,0,0)
						[Label(TEXT("Count chairs, standing guests or whole banquet tables. The aisle width applies between blocks, across rows and along both sides."),10)]];
		}
		TSharedRef<SWidget> Field(const FString& Caption,int Index,const FString& Hint=TEXT("Auto"))
		{
			return SNew(SVerticalBox)
				+SVerticalBox::Slot().AutoHeight().Padding(0,0,0,5)[SNew(STextBlock).Font(Font(10,true)).ColorAndOpacity(Muted)
					.Text_Lambda([Index,Caption]{ return FText::FromString(MeasureLabel(Caption,Index<2 ? EMeasure::Scalar : EMeasure::Distance)); })]
				+SVerticalBox::Slot().AutoHeight()[SAssignNew(Fields[Index],STSAVMathText,Index==0 ? ETSAVNumber::Text : Index==1 ? ETSAVNumber::Guests : ETSAVNumber::Real).Padding(FMargin(7,6)).Font(Font(13))
					.HintText(FText::FromString(Hint)).Text(FText::FromString(Index==1 ? TEXT("120") : TEXT(""))).SelectAllTextWhenFocused(true)
					.OnTextChanged_Lambda([this](const FText&) { if (Status && !bConverting) Refresh(); })];
		}
		FString Read(int I) const { return Fields[I]->GetText().ToString().TrimStartAndEnd(); }
		double Factor() const { return TSAVUnits::ToCm(1.); }
		bool ActiveVideoNumber(const void* Target) const
		{
			const auto& V=Options.Video;
			if (Target==&V.Cameras) return Options.HasVideo();
			if (!Options.bVideo) return false;
			if (Target==&V.SideOffsetCm) return true;
			const auto& P=V.Projection;
			if (Target==&P.Width || Target==&P.Height || Target==&P.Distance || Target==&V.ProjectionBottomCm)
				return V.bProjection;
			return Options.bAdvanced && !V.bProjection;
		}
		void ChangeUnits(bool Feet)
		{
			if(Feet==TSAVUnits::Feet()) return;
			FString Reason;
			if (!ReadDimensions(Reason)) { Feedback(Reason,true); return; }
			for (const auto& Entry:Numbers)
			{
				if (Entry.Tab==2 && !ActiveVideoNumber(Entry.Target)) continue;
				if (Entry.Kind!=EMeasure::Scalar && !Entry.ReadValue())
				{
					Feedback(FString::Printf(TEXT("Finish entering %s on %s before changing app units."),*Entry.Caption,Pages[Entry.Tab]),true);
					return;
				}
			}
			const float Dims[]={Options.RoomWidthCm,Options.RoomDepthCm,Options.StageWidthCm,Options.StageDepthCm};
			bConverting=true;
			TSAVUnits::SetFeet(Feet);
			for(int I=0;I<4;++I)
				if(Dims[I]>0) Fields[I+2]->SetText(FText::FromString(TSAVUnits::Number(Dims[I]/Factor(),6)));
			for (const auto& Entry:Numbers) if (Entry.Kind!=EMeasure::Scalar) Entry.RefreshDisplay();
			// Embedded stage, FOH and truss editors also contain static manufacturer
			// menus. Recreate their controls from the same option objects in new units.
			StageEditor->SetContent(StageControls());
			DeskEditor->SetContent(FOHControls());
			TrussEditor->SetContent(TrussPage());
			BackdropRigEditor->SetContent(BackdropRigControls());
			ModelsEditor->SetContent(ModelsPage());
			bConverting=false;
			Refresh();
		}
		bool ReadOptions(FString& Reason)
		{
			for (const auto& Entry : Numbers)
			{
				if (Entry.Tab==0) { if (!Options.Seating.bCustom || Options.Seating.bManual) continue; }
				else if (Entry.Tab==2) { if (!ActiveVideoNumber(Entry.Target)) continue; }
				else if (Entry.Tab==9) { if(!Options.Backdrop.bEnabled) continue; }
				else if (Entry.Tab==5 ? !Options.StageImport.Empty() : !Options.bAdvanced && Entry.Tab!=4 && Entry.Target!=&Options.Rig.UplightCount) continue;
				if ((Entry.Tab==1 && !Options.bAudio) || (Entry.Tab==3 && !Options.bLighting)) continue;
				if (!Entry.ReadValue())
				{
					Reason=FString::Printf(TEXT("%s  |  Enter a valid value for %s."),Pages[Entry.Tab],*Entry.Caption);
					return false;
				}
			}
			if(Options.Backdrop.bEnabled)
			{
				if (BackdropColumns<1 || BackdropColumns>64 || BackdropRows<1 || BackdropRows>64)
				{Reason=TEXT("LED backdrop  |  Enter 1 to 64 columns and rows.");return false;}
				auto& B=Options.Backdrop;
				// Keep the cabinet dimensions from the editable fields.
				BaseShape.PanelWidthCm=B.PanelWidthCm;
				BaseShape.PanelHeightCm=B.PanelHeightCm;
				static_cast<FTSAVLEDShape&>(B)=BaseShape;
				B.Resize(BackdropColumns,BackdropRows);
				if (B.bUseCanvasMapping && B.CabinetPixelOffsets.IsEmpty() && B.CanvasPosition==FIntPoint::ZeroValue
					&& B.PanelResolutionX>0 && B.PanelResolutionX<=32768 && B.PanelResolutionY>0 && B.PanelResolutionY<=32768)
				{
					B.CanvasResolution.X=FMath::Max(B.CanvasResolution.X,B.Resolution().X);
					B.CanvasResolution.Y=FMath::Max(B.CanvasResolution.Y,B.Resolution().Y);
				}
				if(CurveMode==1 || CurveMode==2)
				{
					if(FMath::Abs(BendAngle)>90 || !FMath::IsNearlyEqual(BendAngle,FMath::GridSnap(BendAngle,.5f),.0001f))
					{Reason=TEXT("LED backdrop  |  Use half-degree increments between -90 and 90.");return false;}
					if (FMath::Abs(BendAngle)*(B.Columns-(CurveMode==1?1:0))>=360)
					{Reason=TEXT("LED backdrop  |  This curve closes on itself. Reduce the angle or cabinet count.");return false;}
				}
				if (CurveMode!=3) B.Bend(CurveMode ? BendAngle : 0.f,CurveMode==2);
			}
			SyncJoints();
			if(!Read(0).IsEmpty() && !UTSAVProjectSubsystem::IsProjectNameValid(Read(0),Reason)) return false;
			FString Number=Read(1);
			// Accept the thousands separator used by the adjacent capacity label.
			if ((Number.Len()==5 || Number.Len()==6) && Number[Number.Len()-4]==',')
				Number.RemoveAt(Number.Len()-4,1);
			if(Number.IsEmpty() || Number.Len()>5 || !Number.IsNumeric() || Number.Contains(TEXT(".")) ||
				!LexTryParseString(Options.Guests,*Number) || Options.Guests<1 || Options.Guests>FTSAVEventBuilder::MaxGuests)
			{
				Reason=TEXT("Enter a whole number of guests from 1 to 20,000."); return false;
			}
			return ReadDimensions(Reason);
		}
		bool ReadDimensions(FString& Reason)
		{
			float* Dims[]={&Options.RoomWidthCm,&Options.RoomDepthCm,&Options.StageWidthCm,&Options.StageDepthCm};
			for(int I=0;I<4;++I)
			{
				const bool bReplaced=I<2 ? !Options.RoomImport.Empty() : !Options.StageImport.Empty();
				if (bReplaced) continue;
				const FString Value=Read(I+2);
				if(Value.IsEmpty()) { *Dims[I]=0; continue; }
				double Amount=0;
				if(!Value.IsNumeric() || !LexTryParseString(Amount,*Value) || !FMath::IsFinite(Amount) || Amount<=0 || Amount>10000)
				{
					Reason=TEXT("Enter positive dimensions, or leave them blank for automatic sizing."); return false;
				}
				*Dims[I]=static_cast<float>(FMath::RoundToDouble(Amount*Factor()*100.)/100.);
			}
			return true;
		}
		void Feedback(const FString& Message,bool bError)
		{
			Status->SetColorAndOpacity(bError?FLinearColor(1,.55f,.27f):Muted);
			Status->SetText(FText::FromString(Message));
		}
		void Refresh()
		{
			FString Reason;
			FTSAVEventLayout Layout;
			bValid=ReadOptions(Reason) && FTSAVEventBuilder::Plan(Options,Layout,Reason);
			// Keep the map editable when an obstacle or a smaller room conflicts with a manual pin.
			const bool bMapReady=bValid || !Layout.ConfidenceConflicts.IsEmpty() || (!Layout.CameraConflicts.IsEmpty() && !Layout.CameraPositions.IsEmpty());
			Plan->Layout=bMapReady ? Layout : FTSAVEventLayout();
			if (Layout.BackdropFaceWidthCm>0) HeaderSpanCm=Layout.BackdropFaceWidthCm;
			Plan->Bind(Options,[this]{Refresh();});
			BackdropPreview->Draft=Options.Backdrop;
			BackdropPreview->Path=Plan->Layout.BackdropPath;
			BackdropPreview->Invalidate(EInvalidateWidgetReason::Paint);
			if (Layout.StageWidthCm>0) Dimensions=FVector(Layout.StageWidthCm,Layout.StageDepthCm,Layout.StageHeightCm);
			if (Options.bDrape) Options.Drape.FitHeaderMotors(float(Dimensions.X));
			// Do not copy imported mesh payloads on every keystroke.
			Plan->Options.bAdvanced=Options.bAdvanced;
			Plan->Options.bOutdoor=Options.bOutdoor && Options.RoomImport.Empty();
			Plan->Options.bAudio=Options.bAudio;
			Plan->Options.bVideo=Options.bVideo;
			Plan->Options.bCenterWideShot=Options.bCenterWideShot;
			Plan->Options.Video=Options.Video;
			Plan->Options.Guests=Options.Guests;
			Plan->Options.Stage=Options.Stage;
			Plan->Options.Drape=Options.Drape;
			Plan->Options.FOH=Options.FOH;
			Plan->FOHStairs.Reset();
			if (bMapReady && Options.FOH.bEnabled && Options.FOH.StairPlacement)
			{
				FTSAVStagePlan Platform;
				FString Ignored;
				if (Options.FOH.Plan(Platform,Ignored)) Plan->FOHStairs=MoveTemp(Platform.Stairs);
			}
			Plan->Stairs.Reset();
			if (bMapReady && Options.StageImport.Empty())
			{
				auto& Spec=Plan->Options.Stage;
				Spec.Width=Dimensions.X;
				Spec.Depth=Dimensions.Y;
				Spec.Height=Dimensions.Z;
				FTSAVStagePlan Stage;
				FString Ignored;
				if (Stage.Build(Spec,Ignored)) Plan->Stairs=MoveTemp(Stage.Stairs);
			}
			Plan->Invalidate(EInvalidateWidgetReason::Paint);
			const TCHAR* Unit=TSAVUnits::DistanceUnit();
			FString Detail;
			if(bValid && Options.Backdrop.bEnabled && Page==9)
			{
				const auto& B=Options.Backdrop;
				Detail=FString::Printf(TEXT("Stage     %s x %s\nBackdrop    %s wide   /   %s high\nTop with support    %s from floor\nVideo    %s   /   %d screen%s total"),
					*TSAVUnits::Length(Layout.StageWidthCm),*TSAVUnits::Length(Layout.StageDepthCm),
					*TSAVUnits::Length(Layout.BackdropFaceWidthCm),*TSAVUnits::Length(Layout.BackdropFaceHeightCm),
					*TSAVUnits::Length(Layout.BackdropBounds.Max.Z),*B.Output.ToString(),Layout.ScreenCount,Layout.ScreenCount==1?TEXT(""):TEXT("s"));
				if (B.OnDeck())
					Detail+=FString::Printf(TEXT("\nDepth to stage lip    %s"),*TSAVUnits::Length(FMath::Max(0.,Layout.BackdropBounds.Min.X+Layout.StageDepthCm*.5)));
				else if (B.bFlown)
					Detail+=FString::Printf(TEXT("\n%s F34    %d motor%s    /    %s"),B.HeaderRig.bBlack?TEXT("Black"):TEXT("Silver"),
						B.HeaderRig.Picks,B.HeaderRig.Picks==1?TEXT(""):TEXT("s"),*B.HeaderRig.Motor);
				else if (B.bUseFantekTowers)
					Detail+=FString::Printf(TEXT("\n%s F34    /    2 Fantek towers"),B.HeaderRig.bBlack?TEXT("Black"):TEXT("Silver"));
			}
			else if(bValid)
			{
				Detail=FString::Printf(TEXT("%s     %.1f x %.1f %s\nStage     %.1f x %.1f %s\n%d guests   /   %d %s"),
					!Options.RoomImport.Empty() ? TEXT("Model") : Options.bOutdoor ? TEXT("Site") : TEXT("Room"),
					Layout.RoomWidthCm/Factor(),Layout.RoomDepthCm/Factor(),Unit,Layout.StageWidthCm/Factor(),Layout.StageDepthCm/Factor(),Unit,
					Options.Guests,Layout.Tables ? Layout.Tables : Layout.Rows,Layout.Tables ? TEXT("tables") : TEXT("rows"));
				if (Options.Seating.bManual) Detail=Detail.Left(Detail.Find(TEXT("\n"),ESearchCase::CaseSensitive,ESearchDir::FromEnd))+TEXT("\nCustom seating   /   Place in viewer");
				if(Options.bDrape) Detail+=FString::Printf(TEXT("\nDrape   %.1f x %.1f %s   /   %s"),Layout.DrapeWidth/Factor(),Options.Drape.Height/Factor(),
					Unit,Options.Drape.bFlown ? TEXT("flown") : TEXT("floor"));
				if(Options.bLighting) Detail+=FString::Printf(TEXT("\n%d patched lights"),Layout.Lights);
				if (Layout.FirstUniverse)
					Detail+=FString::Printf(TEXT("   /   U%d.%03d - U%d.%03d"),Layout.FirstUniverse,Layout.FirstAddress,Layout.LastUniverse,Layout.LastAddress);
				if (!Layout.Uplights.IsEmpty())
				{
					int32 Moved=0;
					for (const auto& Light:Layout.Uplights) Moved+=int32(Light.bManual);
					Detail+=Moved ? FString::Printf(TEXT("\n%d uplights   /   %d moved"),Layout.Uplights.Num(),Moved) :
						FString::Printf(TEXT("\n%d uplights  /  ~%.1f %s apart"),Layout.Uplights.Num(),Layout.UplightPitchCm/Factor(),Unit);
				}
				if(Options.Video.ConfidenceCount) Detail+=FString::Printf(TEXT("\n%d confidence monitor%s"),Options.Video.ConfidenceCount,Options.Video.ConfidenceCount==1 ? TEXT(""):TEXT("s"));
				if(Layout.ScreenCount) Detail+=FString::Printf(TEXT("\n%d screen%s   /   %d camera%s"),Layout.ScreenCount,
					Layout.ScreenCount==1 ? TEXT("") : TEXT("s"),Options.Video.FeedCount(),Options.Video.FeedCount()==1 ? TEXT("") : TEXT("s"));
				else if(Options.HasVideo()) Detail+=FString::Printf(TEXT("   /   %d camera%s"),Options.Video.FeedCount(),Options.Video.FeedCount()==1 ? TEXT("") : TEXT("s"));
				if(Options.bVideo && Options.Video.bProjection)
					Detail+=FString::Printf(TEXT("\n%s projection    %.2f x %.2f %s"),Options.Video.Projection.bRear ? TEXT("Rear") : TEXT("Front"),
						Layout.ScreenWidthCm/Factor(),Layout.ScreenHeightCm/Factor(),Unit);
				else if(Options.bAdvanced && Options.bVideo)
					Detail+=FString::Printf(TEXT("\nSides    %.2f x %.2f %s   /   %d x %d px"),Layout.ScreenWidthCm/Factor(),Layout.ScreenHeightCm/Factor(),Unit,
						Options.Video.Columns*Options.Video.PixelsX,Options.Video.Rows*Options.Video.PixelsY);
				if(Options.Backdrop.bEnabled)
					Detail+=FString::Printf(TEXT("\nBackdrop    %d x %d px   /   %s"),Options.Backdrop.Resolution().X,Options.Backdrop.Resolution().Y,*Options.Backdrop.Output.ToString());
				if(Layout.AudioCount) Detail+=FString::Printf(TEXT("\n%d PA and rack items"),Layout.AudioCount);
				Detail+=FString::Printf(TEXT("\nFOH   /   %d table%s   /   %.1f %s from stage lip"),Options.FOH.TableCount,
					Options.FOH.TableCount==1 ? TEXT("") : TEXT("s"),(-Layout.DeskX-Layout.StageDepthCm*.5f)/Factor(),Unit);
				if (Options.FOH.bEnabled) Detail+=FString::Printf(TEXT("   /   %.1f %s high"),Options.FOH.Top()/Factor(),Unit);
			}
			if (Guided() && bValid)
			{
				Detail=FString::Printf(TEXT("Guests   %d   /   Rows   %d   /   Lights   %d\nStage   %s x %s\nScreens   %d   /   Cameras   %d"),
					Options.Guests,Layout.Rows,Layout.Lights,*TSAVUnits::Length(Layout.StageWidthCm),*TSAVUnits::Length(Layout.StageDepthCm),
					Layout.ScreenCount,Layout.CameraCount);
			}
			Summary->SetText(FText::FromString(Detail));
			if (!bValid) Feedback(Reason,true);
			else if (Options.Backdrop.bEnabled && Options.Backdrop.OnDeck() && Plan->Stairs.ContainsByPredicate([&Layout](const auto& Flight){
				return Flight.Edge==3 && FMath::Abs(Flight.Offset)<(Layout.BackdropFaceWidthCm+Flight.Length)*.5f;
			}))
				Feedback(TEXT("A rear stair lines up with the backdrop. Check access or move the stairs in Stage."),true);
			else if (Options.Backdrop.bEnabled && Options.Backdrop.bUseFantekTowers && Layout.BackdropBounds.Max.Z>840.)
				Feedback(TEXT("Backdrop exceeds modeled tower travel. Lower the wall or select another support."),true);
			else if (Layout.bReviewPatch)
				Feedback(TEXT("Generic mode for preview only. Verify the fixture profile and DMX footprint before connecting a rig."),true);
			else if (Layout.bHasPixels)
				Feedback(TEXT("Surface pixels glow without projecting a beam. For a wall wash choose a PAR or wash fixture."),false);
			else if (Options.bAdvanced && Options.bVideo && !Options.Video.bProjection && Options.Video.bUseFantekTowers &&
				Options.Video.BottomCm+Layout.ScreenHeightCm>745)
				Feedback(TEXT("The wall is above the tower preview height. Check Video before relying on the layout."),true);
			else if (Options.RoomImport.HasRoomBounds())
				Feedback(FString::Printf(TEXT("Using the selected interior. Clear height %s. Check columns, beams and actual rigging points."),*TSAVUnits::Length(Options.RoomImport.InteriorSizeCm().Z)),false);
			else if (!Options.RoomImport.Empty() && Options.RoomImport.SizeCm().Z>0 &&
				Options.RoomImport.SizeCm().Z<Layout.WallHeightCm)
				Feedback(TEXT("Imported venue height is below the suggested clearance. Check equipment and overhead space."),true);
			else if (Options.Guests>1500)
				Feedback(TEXT("All guests are counted. Large events use simplified people and furniture."),false);
			else if (bInferred) Feedback(TEXT("Older or hand-built show. Review estimated settings before applying. Added objects stay in place."),true);
			else if (bEditing) Feedback(TEXT("Update the generated layout and automatic cables in one undo step. Added objects stay in place."),false);
			else Feedback(TEXT("You can move equipment or undo the entire layout after you build."),false);
		}
		void Close() { if(Owner.IsValid()) Owner->RemoveFromParent(); }
#if !UE_BUILD_SHIPPING
		bool ReviewUnits()
		{
			const bool bOriginal=TSAVUnits::Feet();
			Options.bAdvanced=true;
			ChangeUnits(true);
			auto Write=[this](const TCHAR* Name,const TCHAR* Value)
			{
				for (const auto& Entry:Numbers)
					if (Entry.Caption==Name) Entry.Edit->SetText(FText::FromString(Value));
			};
			Fields[2]->SetText(FText::FromString(TEXT("150.5")));
			Fields[4]->SetText(FText::FromString(TEXT("32")));
			Options.Seating.bCustom=true;
			Write(TEXT("Aisle width"),TEXT("4.5"));
			Write(TEXT("Rows per block"),TEXT("3"));
			Write(TEXT("Array top"),TEXT("18.25"));
			Write(TEXT("Height, 0 for Auto"),TEXT("30"));
			Write(TEXT("Width"),TEXT("24"));
			Write(TEXT("Height"),TEXT("12"));
			Write(TEXT("Trim from floor"),TEXT("21"));
			Write(TEXT("Bottom above floor"),TEXT("6.5"));
			Options.Backdrop.bEnabled=true;
			Options.Backdrop.bFlown=true;
			CurveMode=2;
			Write(TEXT("Cabinet width"),TEXT("20"));
			Write(TEXT("Lift above deck"),TEXT("1.5"));
			Write(TEXT("Extra gap per side"),TEXT("4"));
			Write(TEXT("Degrees per cabinet"),TEXT("-3.5"));
			SizeBackdrop(14,6);
			Write(TEXT("Extra space behind desk"),TEXT("4"));
			bIndividualAngles=true;
			AngleValues={1.25f,2.75f,4.5f};
			Refresh();
			auto CheckPhysical=[this]
			{
				return FMath::IsNearlyEqual(Options.RoomWidthCm,4587.24f,.005f) &&
					FMath::IsNearlyEqual(Options.Seating.AisleWidthCm,137.16f,.005f) && Options.Seating.RowsPerBlock==3 &&
					FMath::IsNearlyEqual(Options.StageWidthCm,975.36f,.005f) &&
					FMath::IsNearlyEqual(Options.DeckHeightCm,76.2f,.005f) &&
					FMath::IsNearlyEqual(Options.Audio.TopCm,556.26f,.005f) &&
					Options.Audio.JointAnglesDeg==AngleValues &&
					FMath::IsNearlyEqual(Options.Video.WidthMm,609.6f,.005f) &&
					FMath::IsNearlyEqual(Options.Video.HeightMm,304.8f,.005f) &&
					FMath::IsNearlyEqual(Options.Video.BottomCm,198.12f,.005f) &&
					FMath::IsNearlyEqual(Options.Video.SideOffsetCm,121.92f,.005f) &&
					FMath::IsNearlyEqual(Options.Backdrop.PanelWidthCm,50.8f,.005f) &&
					FMath::IsNearlyEqual(Options.Backdrop.BottomCm,45.72f,.005f) &&
					Options.Backdrop.Resolution()==FIntPoint(1792,768) &&
					Options.Backdrop.ColumnInternalCurveEnabled.Num()==14 &&
					Options.Backdrop.ColumnInternalCurveEnabled[13] &&
					FMath::IsNearlyEqual(Options.Rig.TrimCm,640.08f,.005f) &&
					FMath::IsNearlyEqual(Options.ExtraRearCm,121.92f,.005f);
			};
			bool bPassed=CheckPhysical();
			const auto OriginalBackdrop=Options.Backdrop;
			auto Patch=OriginalBackdrop;
			Patch.CabinetDataLinks.Init(FIntPoint::ZeroValue,84);
			Patch.CabinetDataLinks[0]=FIntPoint(2,1);
			Patch.CabinetDataLinks[1]=FIntPoint(2,2);
			Patch.bUseCanvasMapping=false;
			StageBackdropMap(Patch);
			bPassed &= !Options.Backdrop.bUseCanvasMapping && Options.Backdrop.CabinetDataLinks==Patch.CabinetDataLinks;
			Patch.bUseCanvasMapping=true;
			Patch.CanvasResolution=FIntPoint(1920,1080);
			Patch.CanvasPosition=FIntPoint(32,12);
			Patch.CabinetPixelOffsets.Reset();
			for (int32 I=0;I<84;++I) Patch.CabinetPixelOffsets.Emplace(I%14*128,I/14*128);
			Swap(Patch.CabinetPixelOffsets[0],Patch.CabinetPixelOffsets[1]);
			StageBackdropMap(Patch);
			for (bool bUseFeet:{false,true,false,true})
			{
				ChangeUnits(bUseFeet);
				bPassed=bPassed && CheckPhysical() && TSAVUnits::Feet()==bUseFeet &&
					Options.Backdrop.bUseCanvasMapping && Options.Backdrop.CanvasPosition==Patch.CanvasPosition &&
					Options.Backdrop.CanvasResolution==Patch.CanvasResolution &&
					Options.Backdrop.CabinetPixelOffsets==Patch.CabinetPixelOffsets &&
					Options.Backdrop.CabinetDataLinks==Patch.CabinetDataLinks;
				for (const auto& Entry:Numbers)
					if (Entry.Caption==TEXT("Width"))
						bPassed=bPassed && FMath::IsNearlyEqual(FCString::Atod(*Entry.Edit->GetText().ToString()),bUseFeet?24.:609.6,.001);
			}
			StageBackdropMap(OriginalBackdrop);
			Fields[2]->SetText(FText::GetEmpty());
			Fields[4]->SetText(FText::GetEmpty());
			Options.bAdvanced=false;
			Options.Backdrop.bFlown=false;
			Write(TEXT("Max per row in a block"),TEXT("4"));
			Refresh();
			bPassed &= Options.Seating.MaxAcross==4;
			FitBackdropWidth();
			bPassed &= bValid && Plan->Layout.ScreenCount==3 && Plan->Layout.BackdropFaceWidthCm<=Plan->Layout.StageWidthCm+.01;
			// Hidden fields must not invalidate a change of screen type.
			Options.Video.bProjection=true;
			Write(TEXT("Image width"),TEXT("14"));
			Write(TEXT("Lens to screen"),TEXT("21"));
			Write(TEXT("Panels / circuit"),TEXT(""));
			Refresh();
			bPassed &= bValid && FMath::IsNearlyEqual(Plan->Layout.ScreenWidthCm,426.72f,.005f);
			ChangeUnits(false);
			bPassed &= bValid && FMath::IsNearlyEqual(Options.Video.Projection.Distance,640.08f,.005f);
			Options.Video.bProjection=false;
			Options.bAdvanced=true;
			Write(TEXT("Panels / circuit"),TEXT("8"));
			Write(TEXT("Image width"),TEXT(""));
			Refresh();
			bPassed &= bValid && FMath::IsNearlyEqual(Plan->Layout.ScreenWidthCm,Options.Video.WidthMm*Options.Video.Columns*.1f,.005f);
			Options.bAdvanced=false;
			Options.bVideo=false;
			Refresh();
			bPassed &= bValid && Plan->Layout.ScreenCount==1 && Plan->Layout.CameraCount==2;
			Options.bVideo=true;
			Options.bAdvanced=true;
			ChangeUnits(bOriginal);
			return bPassed;
		}
#endif
		void Build()
		{
			Refresh();
			if(!bValid || !Owner.IsValid()) return;
			FString Message;
			FTSAVEventLayout Layout;
			UTSAVProjectSubsystem* Project=Owner->GetGameInstance()->GetSubsystem<UTSAVProjectSubsystem>();
			if (Guided())
			{
				if (!Project || Session!=Project->PlanSession)
				{ Feedback(TEXT("Project changed. Cancel and reopen First event."),true); return; }
				for (int32 I=0; I<GFinish; ++I)
				{
					if (Done(I)) continue;
					Visit(I);
					Feedback(TEXT("Review this setting before you build. Skip uses the example."),true);
					return;
				}
				if (!At(GFinish)) { Visit(GFinish); return; }
				if (!TSAVOpening66::BuildGuided(Owner->GetWorld(),Options,Message)) { Feedback(Message,true); return; }
				if (!Read(0).IsEmpty()) Project->SetProjectName(Read(0));
				const auto Next=ContinueTour;
				Close();
				Next.ExecuteIfBound();
				return;
			}
			if (bEditing)
			{
				if (!Project || Project->PlanSession!=Session) { Feedback(TEXT("The active project changed. Cancel and reopen Edit Show."),true); return; }
				if (!FTSAVEventBuilder::Update(Owner->GetWorld(),Options,Layout,Message)) { Feedback(Message,true); return; }
				if (Options.Seating.bManual) FTSAVSeatingTool::Open(Owner->GetOwningPlayer());
				Close();
				return;
			}
			if(!FTSAVEventBuilder::Build(Owner->GetWorld(),Options,Layout,Message)) { Feedback(Message,true); return; }
			Project->SetProjectName(Read(0).IsEmpty()?FString(Names[int(Options.Preset)]) : Read(0));
			if(auto* Player=Cast<ATSAVPlayerController>(Owner->GetOwningPlayer())) Player->ViewFrom(Layout.ViewLocation,Layout.ViewTarget);
			if (Options.Seating.bManual) FTSAVSeatingTool::Open(Owner->GetOwningPlayer());
			Close();
		}
		bool bIndividualAngles=false;
		int32 BackdropColumns=12, BackdropRows=6, CurveMode=0;
		float BendAngle=-4.f;
		FTSAVLEDShape BaseShape;
		bool bHasCustomShape=false;
		bool bShowBackdropRig=false;
		float HeaderSpanCm=600.f;
		TSharedPtr<SBox> BackdropRigEditor;
		TSharedPtr<SBackdropPreview> BackdropPreview;
		int32 DisplayedJoints=0;
		TArray<float> AngleValues;
		TSharedPtr<SVerticalBox> JointRows;
		FTSAVEventOptions Options;
		FVector Dimensions=FVector(975.36,487.68,80);
		int32 Page=0;
		TSharedPtr<SScrollBox> Body;
		TSharedPtr<SBox> MapHost;
		TSharedPtr<SBox> StageEditor,TrussEditor,ModelsEditor,DeskEditor;
		struct FNumberCheck
		{
			int32 Tab;
			FString Caption;
			EMeasure Kind;
			TSharedPtr<SEditableTextBox> Edit;
			TFunction<bool()> ReadValue;
			TFunction<void()> RefreshDisplay;
			const void* Target;
		};
		TArray<FNumberCheck> Numbers;
		TWeakObjectPtr<UTSAVEventWidget> Owner;
		TSharedPtr<SEditableTextBox> Fields[6];
		TSharedPtr<SPlan> Plan;
		TSharedPtr<STextBlock> Summary,Status;
		bool bValid=false,bConverting=false;
		bool bEditing=false,bInferred=false;
		FGuid Session;
	};
}

TSharedRef<SWidget> UTSAVEventWidget::RebuildWidget()
{
	return TSAVWindow::WithTitleBar(GetWorld() ? GetWorld()->GetGameViewport() : nullptr,
		FSimpleDelegate::CreateWeakLambda(this,[this]
		{
			UTSAVProjectBrowserWidget::Open(GetOwningPlayer(),ETSAVProjectAction::Quit);
		}), SNew(TSAVWelcome::SEventSetup).Owner(this));
}

bool UTSAVEventWidget::Guide(APlayerController* PC,FSimpleDelegate OnBuilt)
{
	using namespace TSAVWelcome;
	if (!IsValid(PC) || !PC->GetWorld()) return false;
	FString Why;
	if (!TSAVOpening66::CanBuild(PC->GetWorld(),Why)) return false;
	TArray<UUserWidget*> All;
	UWidgetBlueprintLibrary::GetAllWidgetsOfClass(PC,All,UTSAVMainWidget::StaticClass(),true);
	for (auto* Candidate : All)
	{
		auto* Main=CastChecked<UTSAVMainWidget>(Candidate);
		if (Main->GetOwningPlayer()!=PC) continue;
		TGuardValue<TWeakObjectPtr<APlayerController>> Opening(GuidePlayer,TWeakObjectPtr<APlayerController>(PC));
		TGuardValue<FSimpleDelegate> Callback(PendingGuide,OnBuilt);
		ActiveGuide.Reset();
		Main->LightingAction(ETSAVMenuAction::EditShow);
		return ActiveGuide.IsValid();
	}
	return false;
}

#if !UE_BUILD_SHIPPING
bool UTSAVEventWidget::ReviewGuide(int32 Phase,FString& Error)
{
	if (auto GuidePanel=TSAVWelcome::ActiveGuide.Pin()) return GuidePanel->Exercise(Phase,Error);
	Error=TEXT("Missing guided Advanced start builder.");
	return false;
}
#endif
