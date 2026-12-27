// Copyright TSAV. All Rights Reserved.
#include "UI/TSAVMainWidget.h"

#include "Core/TSAVUnits.h"
#include "Components/TextBlock.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformProcess.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/GameViewportClient.h"
#include "Engine/World.h"
#include "Framework/Application/SlateApplication.h"
#include "GameFramework/GameUserSettings.h"
#include "Interaction/TSAVBlockingBindings.h"
#include "Interaction/TSAVCameraPreferences.h"
#include "Interaction/TSAVPlayerController.h"
#include "Interaction/TSAVViewerPreferences.h"
#include "Lighting/TSAVArtNetOutput.h"
#include "Misc/App.h"
#include "Project/TSAVPlanningSubsystem.h"
#include "Project/TSAVProjectSubsystem.h"
#include "Styling/CoreStyle.h"
#include "Timeline/TSAVTimeline.h"
#include "TSAVBindingRows.h"
#include "TSAVDialogStyle.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SComboButton.h"
#include "Widgets/Input/SEditableTextBox.h"
#include "Widgets/Input/SSlider.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SScaleBox.h"
#include "Widgets/Layout/SScrollBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Text/STextBlock.h"

namespace TSAVSettings
{
	using namespace TSAVDialog;
	using A=ETSAVMenuAction;
	enum class EPage : uint8 { Project,Graphics,Viewer,Blocking,Camera,Bindings,Show,Count };
	static constexpr const TCHAR* Titles[]={TEXT("Project"),TEXT("Graphics"),TEXT("3D viewer"),
		TEXT("Blocking"),TEXT("Camera control"),TEXT("Keybinds"),TEXT("Show control")};
	static_assert(UE_ARRAY_COUNT(Titles)==int32(EPage::Count));
	static const FLinearColor Ocean(.009f,.19f,.216f), Mint(.23f,.86f,.77f), RowColor(.023f,.037f,.061f);
	static const FSlateBrush* Flat(){return FCoreStyle::Get().GetBrush("WhiteBrush");}
	static FText Txt(const FString& S){return FText::FromString(S);}
	static TSharedRef<STextBlock> Text(const FString& S,int32 Pt=12,FLinearColor Color=Label,bool Bold=false)
	{
		return SNew(STextBlock).Text(Txt(S)).ColorAndOpacity(Color)
			.Font(FCoreStyle::GetDefaultFontStyle(Bold?"Bold":"Regular",Pt));
	}

	static TSharedRef<SButton> Button(const FString& Name,TFunction<void()> Run,FLinearColor Tint=Surface)
	{
		return SNew(SButton).ButtonStyle(ButtonStyle()).ButtonColorAndOpacity(Tint)
			.ContentPadding(FMargin(15,9)).HAlign(HAlign_Center).VAlign(VAlign_Center)
			.OnClicked_Lambda([Run]{Run();return FReply::Handled();})[Text(Name,12,Label,true)];
	}

	static TSharedRef<SWidget> Segments(TArray<FString> Names,TFunction<int32()> Index,TFunction<void(int32)> Set)
	{
		auto Box=SNew(SHorizontalBox);
		for(int32 I=0;I<Names.Num();++I)
		{
			Box->AddSlot().FillWidth(1).Padding(2,0)
			[SNew(SButton).ButtonStyle(ButtonStyle()).HAlign(HAlign_Center).VAlign(VAlign_Center)
				.ButtonColorAndOpacity_Lambda([I,Index]{return Index()==I?Ocean:Surface;})
				.OnClicked_Lambda([Set,I]{Set(I);return FReply::Handled();}).ContentPadding(FMargin(6,7))
				[Text(Names[I],11,Label,true)]];
		}
		return Box;
	}

	struct FQuality
	{
		const TCHAR* Name;
		int32 (UGameUserSettings::*Read)() const;
		void (UGameUserSettings::*Write)(int32);
	};
	static const FQuality Groups[]={
		{TEXT("View distance"),&UGameUserSettings::GetViewDistanceQuality,&UGameUserSettings::SetViewDistanceQuality},
		{TEXT("Shadows"),&UGameUserSettings::GetShadowQuality,&UGameUserSettings::SetShadowQuality},
		{TEXT("Anti-aliasing"),&UGameUserSettings::GetAntiAliasingQuality,&UGameUserSettings::SetAntiAliasingQuality},
		{TEXT("Textures"),&UGameUserSettings::GetTextureQuality,&UGameUserSettings::SetTextureQuality},
		{TEXT("Effects"),&UGameUserSettings::GetVisualEffectQuality,&UGameUserSettings::SetVisualEffectQuality},
		{TEXT("Indirect lighting"),&UGameUserSettings::GetGlobalIlluminationQuality,&UGameUserSettings::SetGlobalIlluminationQuality},
		{TEXT("Reflections"),&UGameUserSettings::GetReflectionQuality,&UGameUserSettings::SetReflectionQuality},
		{TEXT("Post-processing"),&UGameUserSettings::GetPostProcessingQuality,&UGameUserSettings::SetPostProcessingQuality},
		{TEXT("Shading"),&UGameUserSettings::GetShadingQuality,&UGameUserSettings::SetShadingQuality},
		{TEXT("Foliage"),&UGameUserSettings::GetFoliageQuality,&UGameUserSettings::SetFoliageQuality},
		{TEXT("Landscape"),&UGameUserSettings::GetLandscapeQuality,&UGameUserSettings::SetLandscapeQuality}
	};
	struct FGraphics
	{
		static constexpr int32 Count=UE_ARRAY_COUNT(Groups);
		int32 Quality[Count]{};
		bool Sync=false;
		float Cap=0,Scale=100,MinScale=50,MaxScale=100;
		void Read(UGameUserSettings& U)
		{
			Sync=U.IsVSyncEnabled();
			Cap=U.GetFrameRateLimit();
			float Normalized=0;
			U.GetResolutionScaleInformationEx(Normalized,Scale,MinScale,MaxScale);
			MinScale=FMath::Max(MinScale,50.f);
			// A fresh Unreal profile returns zero until a scale is configured.
			// Leave the underlying automatic setting untouched until edited.
			if(Scale<=0.f)Scale=100.f;
			for(int32 I=0;I<Count;++I)Quality[I]=(U.*Groups[I].Read)();
		}
		void Apply(UGameUserSettings& U,const FGraphics& Before) const
		{
			bool Dirty=false;
			if(Sync!=Before.Sync){U.SetVSyncEnabled(Sync);Dirty=true;}
			if(Cap!=Before.Cap){U.SetFrameRateLimit(Cap);Dirty=true;}
			if(Scale!=Before.Scale){U.SetResolutionScaleValueEx(Scale);Dirty=true;}
			for(int32 I=0;I<Count;++I)
				if(Quality[I]!=Before.Quality[I]){(U.*Groups[I].Write)(Quality[I]);Dirty=true;}
			if(Dirty)
			{
				U.ApplyNonResolutionSettings();
				if(!FApp::IsUnattended()) U.SaveSettings();
			}
		}
		int32 Preset() const
		{
			for(int32 Q:Quality)if(Q!=Quality[0])return INDEX_NONE;
			return Quality[0];
		}
		void SetPreset(int32 Value){for(int32& Q:Quality) Q=Value;}
	};
	struct FProject
	{
		FGuid Session;
		FString Name,Input,Output;
		int32 Rate=30;
		bool bFeet=true,bCable=true;
	};
}

// One draft survives tab changes. A cancelled page never touches the transport,
// live outputs, Windows display settings, project contents or input contexts.
class STSAVSettings final : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(STSAVSettings) {}
		SLATE_ARGUMENT(UTSAVMainWidget*, Owner)
	SLATE_END_ARGS()
	void Construct(const FArguments& Args);
	bool SupportsKeyboardFocus() const override {return true;}
	FReply OnKeyDown(const FGeometry&,const FKeyEvent& Key) override
	{
		if(Key.GetKey()==EKeys::Escape) Cancel();
		return FReply::Handled();
	}
	FReply OnMouseButtonDown(const FGeometry&,const FPointerEvent&) override {return FReply::Handled();}
	FReply OnMouseWheel(const FGeometry&,const FPointerEvent&) override {return FReply::Handled();}
private:
	friend class UTSAVMainWidget;
	using Page=TSAVSettings::EPage;
	TWeakObjectPtr<UTSAVMainWidget> Host;
	TWeakObjectPtr<UTSAVProjectSubsystem> Project;
	TWeakObjectPtr<UTSAVPlanningSubsystem> Planning;
	TWeakObjectPtr<UTSAVTimeline> Timeline;
	TSharedPtr<SVerticalBox> Body;
	TSharedPtr<SScrollBox> Scroll;
	Page Active=Page::Project;
	bool bViewerKeys=false;
	FString Error;
	TSAVSettings::FProject Initial,Event;
	TSAVSettings::FGraphics Original,Graphics;
	FTSAVViewerPreferences Viewer;
	FTSAVBlockingBindings Blocking;
	FTSAVCameraPreferences Camera;
	void Open(Page Next);
	void Cancel(){if(Host.IsValid()) Host->CloseSettings();}
	bool Apply(TOptional<ETSAVMenuAction> Next={});
	void ResetPage();
	void Heading(const FString& Name);
	void Note(const FString& Name);
	void Row(const FString& Title,TSharedRef<SWidget> Field,float Width=365);
	void Switch(const FString& Label,bool& Value,const FString& Off=TEXT("Off"),const FString& On=TEXT("On"));
	void Slider(const FString& Name,float& Value,float Min=.25f,float Max=3.f,float Step=.05f,const FString& Unit=TEXT("x"));
	void CameraRate(const FString& Name,float& Value);
	void Link(const FString& Name,const FString& Caption,ETSAVMenuAction Next);
	void Port(bool bInput);
	void DrawProject();
	void DrawGraphics();
	void DrawShow();
};

void STSAVSettings::Construct(const FArguments& Args)
{
	using namespace TSAVSettings;
	Host=Args._Owner;
	auto* Game=Host->GetGameInstance();
	Project=Game->GetSubsystem<UTSAVProjectSubsystem>();
	Planning=Game->GetSubsystem<UTSAVPlanningSubsystem>();
	Timeline=Host->GetWorld()->GetSubsystem<UTSAVTimeline>();
	Initial={Project->PlanSession,Project->GetProjectName(),Timeline->Port(true),Timeline->Port(false),
		Timeline->Rate(),TSAVUnits::Feet(),Planning->IsCableOverlayVisible()};
	Event=Initial;
	Viewer=FTSAVViewerPreferences::Get();
	Blocking=FTSAVBlockingBindings::Get();
	Camera=FTSAVCameraPreferences::Get();
	if(auto* U=GEngine->GetGameUserSettings())Original.Read(*U);
	Graphics=Original;
	auto Nav=SNew(SVerticalBox);
	Nav->AddSlot().AutoHeight().Padding(14,5,0,23)[Text(TEXT("Settings"),22,Label,true)];
	for(int32 I=0;I<int32(Page::Count);++I)
	{
		const Page Tab=Page(I);
		Nav->AddSlot().AutoHeight().Padding(0,2)
		[SNew(SButton).ButtonStyle(ButtonStyle()).ContentPadding(FMargin(0)).HAlign(HAlign_Fill)
			.ButtonColorAndOpacity_Lambda([this,Tab]{return Active==Tab?Ocean:Panel;})
			.OnClicked_Lambda([this,Tab]{Open(Tab);return FReply::Handled();})
			[SNew(SHorizontalBox)
				+SHorizontalBox::Slot().AutoWidth()[SNew(SBox).WidthOverride(3)
					[SNew(SBorder).BorderImage(Flat()).BorderBackgroundColor_Lambda([this,Tab]{
						return Active==Tab?Mint:FLinearColor::Transparent;})]]
				+SHorizontalBox::Slot().FillWidth(1).Padding(13,12)[Text(Titles[I],13,Label,true)]]];
	}
	Nav->AddSlot().FillHeight(1)[SNullWidget::NullWidget];
	Nav->AddSlot().AutoHeight().Padding(13,0,0,3)[Text(TEXT("EVENT PRODUCTION"),9,Muted,true)];
	Nav->AddSlot().AutoHeight().Padding(13,0,0,9)[Text(TEXT("PLANNER"),9,Mint,true)];
	ChildSlot
	[SNew(SBorder).BorderImage(Flat()).BorderBackgroundColor(FLinearColor(.002f,.005f,.012f,.78f)).Padding(16)
		[SNew(SScaleBox).Stretch(EStretch::ScaleToFit).StretchDirection(EStretchDirection::DownOnly)
			[SNew(SBox).WidthOverride(1010).HeightOverride(710)
				[SNew(SBorder).BorderImage(Flat()).BorderBackgroundColor(Surface).Padding(1)
					[SNew(SHorizontalBox)
						+SHorizontalBox::Slot().AutoWidth()
						[SNew(SBox).WidthOverride(213)[SNew(SBorder).Padding(FMargin(12,19)).BorderImage(Flat()).BorderBackgroundColor(Chrome)[Nav]]]
						+SHorizontalBox::Slot().FillWidth(1)
						[SNew(SBorder).BorderImage(Flat()).BorderBackgroundColor(Panel).Padding(FMargin(25,19))
							[SNew(SVerticalBox)
								+SVerticalBox::Slot().AutoHeight().Padding(0,3,0,12)
								[SNew(SHorizontalBox)
									+SHorizontalBox::Slot().FillWidth(1).VAlign(VAlign_Center)
									[SNew(STextBlock).Text_Lambda([this]{return Txt(Titles[int32(Active)]);})
										.ColorAndOpacity(Label).Font(FCoreStyle::GetDefaultFontStyle("Bold",20))]
									+SHorizontalBox::Slot().AutoWidth()[Button(TEXT("Reset tab"),[this]{ResetPage();})]]
								+SVerticalBox::Slot().FillHeight(1)
								[SAssignNew(Scroll,SScrollBox).ScrollBarVisibility(EVisibility::Visible)
									+SScrollBox::Slot()[SAssignNew(Body,SVerticalBox)]]
								+SVerticalBox::Slot().AutoHeight().Padding(0,15,0,0)
								[SNew(SHorizontalBox)
									+SHorizontalBox::Slot().FillWidth(1).VAlign(VAlign_Center).Padding(0,0,14,0)
									[SNew(STextBlock).Text_Lambda([this]{return Txt(Error.IsEmpty()?TEXT("Apply saves changes across all tabs."):Error);})
										.AutoWrapText(true).Font(FCoreStyle::GetDefaultFontStyle("Regular",11))
										.ColorAndOpacity_Lambda([this]{return Error.IsEmpty()?Muted:FLinearColor(1,.49f,.21f);})]
									+SHorizontalBox::Slot().AutoWidth().Padding(0,0,8,0)[Button(TEXT("Cancel"),[this]{Cancel();})]
									+SHorizontalBox::Slot().AutoWidth()[Button(TEXT("Apply & close"),[this]{Apply();},Action)]]]]]]]]];
	Open(Page::Project);
}

void STSAVSettings::Heading(const FString& Name)
{
	Body->AddSlot().AutoHeight().Padding(2,14,10,8)[TSAVSettings::Text(Name,11,TSAVSettings::Mint,true)];
}

void STSAVSettings::Note(const FString& Name)
{
	auto Line=TSAVSettings::Text(Name,11,TSAVDialog::Muted);
	Line->SetAutoWrapText(true);
	Body->AddSlot().AutoHeight().Padding(2,5,16,8)[Line];
}

void STSAVSettings::Row(const FString& Title,TSharedRef<SWidget> Field,float Width)
{
	using namespace TSAVSettings;
	Body->AddSlot().AutoHeight().Padding(0,1,10,1)
	[SNew(SBorder).BorderImage(Flat()).BorderBackgroundColor(RowColor).Padding(FMargin(13,6))
		[SNew(SHorizontalBox)
			+SHorizontalBox::Slot().FillWidth(1).Padding(0,0,10,0).VAlign(VAlign_Center)[Text(Title,12)]
			+SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
			[SNew(SBox).WidthOverride(Width)[Field]]]];
}

void STSAVSettings::Switch(const FString& Name,bool& Value,const FString& Off,const FString& On)
{
	Row(Name,TSAVSettings::Segments({Off,On},[&Value]{return Value?1:0;},[&Value](int32 V){Value=V==1;}));
}

void STSAVSettings::CameraRate(const FString& Name,float& Value)
{
	using namespace TSAVSettings;
	Row(Name,SNew(SHorizontalBox)
		+SHorizontalBox::Slot().FillWidth(1).VAlign(VAlign_Center)
		[SNew(SSlider).MinValue(0.f).MaxValue(1.f).StepSize(.001f)
			.SliderHandleColor(Mint).SliderBarColor(Muted)
			.Value_Lambda([&Value]{return FTSAVCameraPreferences::SliderValue(Value);})
			.OnValueChanged_Lambda([&Value](float V){Value=FTSAVCameraPreferences::SliderRate(V);})]
		+SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
		[SNew(SBox).WidthOverride(87).HeightOverride(32).VAlign(VAlign_Center)
			[SNew(STextBlock).Justification(ETextJustify::Right).ColorAndOpacity(Label)
				.Font(FCoreStyle::GetDefaultFontStyle("Bold",11))
				.Text_Lambda([&Value]{return Txt(FTSAVCameraPreferences::Percent(Value));})]] ,381);
}

void STSAVSettings::Slider(const FString& Name,float& Value,float Min,float Max,float Step,const FString& Unit)
{
	using namespace TSAVSettings;
	Row(Name,SNew(SHorizontalBox)
		+SHorizontalBox::Slot().FillWidth(1).VAlign(VAlign_Center)
		[SNew(SSlider).MinValue(Min).MaxValue(Max).StepSize(Step).MouseUsesStep(true)
			.SliderHandleColor(Mint).SliderBarColor(Muted)
			.Value_Lambda([&Value]{return Value;}).OnValueChanged_Lambda([&Value](float V){Value=V;})]
		+SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
		[SNew(SBox).WidthOverride(87).HeightOverride(32).VAlign(VAlign_Center)
			[SNew(STextBlock).Justification(ETextJustify::Right).ColorAndOpacity(Label)
				.Font(FCoreStyle::GetDefaultFontStyle("Bold",11))
				.Text_Lambda([&Value,Step,Unit]{return Txt((Step<1?FString::Printf(TEXT("%.2f"),Value):FString::Printf(TEXT("%.0f"),Value))+Unit);})]]);
}

void STSAVSettings::Link(const FString& Name,const FString& Caption,ETSAVMenuAction Next)
{
	Row(Name,TSAVSettings::Button(Caption,[this,Next]{Apply(Next);},TSAVDialog::Action),230);
}

void STSAVSettings::DrawProject()
{
	using namespace TSAVSettings;
	Heading(TEXT("CURRENT SHOW"));
	Row(TEXT("Event name"),SNew(SEditableTextBox).Style(TSAVDialog::FieldStyle()).Text(Txt(Event.Name)).Padding(8)
		.Font(FCoreStyle::GetDefaultFontStyle("Regular",12))
		.OnTextChanged_Lambda([this](const FText& Value){Event.Name=Value.ToString();Error.Reset();}),407);
	if(!Project->GetCurrentProjectPath().IsEmpty())
		Note(TEXT("Changing the name starts a new copy. Save the event to write it to a new file."));
	Switch(TEXT("Display units"),Event.bFeet,TEXT("Metric"),TEXT("Feet / lb"));
	Switch(TEXT("Open on startup"),Viewer.bBuilder,TEXT("Empty room"),TEXT("Show builder"));
	Note(TEXT("Units and startup preferences apply to this computer. Changing units preserves physical dimensions."));
	Heading(TEXT("SHOW SETUP"));
	Note(TEXT("These shortcuts apply your settings before opening the selected editor."));
	Link(TEXT("Room, stage, seating and equipment"),TEXT("Edit show"),A::EditShow);
	Link(TEXT("Inventory, power, cable paths and load plan"),TEXT("Show planner"),A::ShowPlanner);
	Heading(TEXT("PROJECT FILES"));
	auto Folder=UTSAVProjectSubsystem::GetProjectsDirectory();
	Note(TEXT("Save the event to keep project changes. Graphics and controls carry over to other events on this computer."));
	Row(TEXT("Saved shows and practice files"),Button(TEXT("Open projects folder"),[Folder]{
		if(IFileManager::Get().MakeDirectory(*Folder,true)) FPlatformProcess::ExploreFolder(*Folder);
	}),230);
}

void STSAVSettings::DrawGraphics()
{
	using namespace TSAVSettings;
	if(!GEngine->GetGameUserSettings()){Note(TEXT("Graphics settings are unavailable in this session."));return;}
	Heading(TEXT("DISPLAY"));
	Switch(TEXT("Vertical sync"),Graphics.Sync);
	Switch(TEXT("Screen motion"),Viewer.bSharpVideo,TEXT("Balanced"),TEXT("Sharp video"));
	Note(TEXT("Sharp video keeps fast pans clear by using only the current frame. Fine edges in the 3D room may shimmer."));
	const TArray<float> Caps={0,30,60,90,120,144};
	Row(TEXT("Frame limit"),Segments({TEXT("Off"),TEXT("30"),TEXT("60"),TEXT("90"),TEXT("120"),TEXT("144")},
		[this,Caps]{return Caps.IndexOfByKey(Graphics.Cap);},[this,Caps](int32 I){Graphics.Cap=Caps[I];}),411);
	if(Graphics.MaxScale>Graphics.MinScale)
		Slider(TEXT("Render scale"),Graphics.Scale,Graphics.MinScale,Graphics.MaxScale,1,TEXT("%"));
	Heading(TEXT("RENDER QUALITY"));
	const TArray<FString> Levels={TEXT("Low"),TEXT("Medium"),TEXT("High"),TEXT("Epic"),TEXT("Cinematic")};
	Row(TEXT("Overall preset"),Segments(Levels,[this]{return Graphics.Preset();},[this](int32 I){Graphics.SetPreset(I);}),464);
	Note(TEXT("A preset sets every quality level below. Adjust individual groups for a custom mix. Lower shadows and effects may hide details in light previews."));
	for (int32 I=0;I<FGraphics::Count;++I)
		Row(Groups[I].Name,Segments(Levels,[this,I]{return Graphics.Quality[I];},[this,I](int32 V){Graphics.Quality[I]=V;}),464);
}

void STSAVSettings::Port(bool bInput)
{
	using namespace TSAVSettings;
	FString& Selected=bInput?Event.Input:Event.Output;
	const auto Name=bInput?TEXT("MIDI input"):TEXT("MIDI output");
	auto Combo=SNew(SComboButton).ComboButtonStyle(TSAVDialog::ComboStyle()).Method(EPopupMethod::UseCurrentWindow)
		.ButtonStyle(ButtonStyle()).ContentPadding(FMargin(11,7)).ButtonColorAndOpacity(Surface).ForegroundColor(Label)
		.ButtonContent()[SNew(STextBlock).ColorAndOpacity(Label).Font(FCoreStyle::GetDefaultFontStyle("Regular",12))
			.Text_Lambda([&Selected]{return Txt(Selected.IsEmpty()?TEXT("Disconnected"):Selected);})];
	TWeakPtr<SComboButton> Weak=Combo;
	Combo->SetOnGetMenuContent(FOnGetContent::CreateLambda([this,bInput,Weak,&Selected]() -> TSharedRef<SWidget>{
		auto List=SNew(SScrollBox);
		TArray<FString> Ports=Timeline->MidiPorts(bInput);
		Ports.Insert(FString(),0);
		for (const FString& Device:Ports)
			List->AddSlot().Padding(1)[Button(Device.IsEmpty()?TEXT("Disconnect"):Device,[Weak,Device,&Selected]{
				Selected=Device;
				if(auto Anchor=Weak.Pin()) Anchor->SetIsOpen(false);
			})];
		return SNew(SBox).MaxDesiredHeight(254)[List];
	}));
	Row(Name,Combo);
}

void STSAVSettings::DrawShow()
{
	using namespace TSAVSettings;
	Heading(TEXT("TIMELINE"));
	const TArray<int32> Rates={24,25,2997,30,60};
	Row(TEXT("Timecode rate"),Segments({TEXT("24"),TEXT("25"),TEXT("29.97 DF"),TEXT("30"),TEXT("60")},
		[this,Rates]{return Rates.IndexOfByKey(Event.Rate);},[this,Rates](int32 I){Event.Rate=Rates[I];}),408);
	Port(true);
	Port(false);
	Note(TEXT("Save the show to keep its rate and MIDI ports. Changing a port disarms it. Open Timeline to arm a port, learn triggers or follow incoming timecode."));
	Heading(TEXT("ROUTING"));
	auto* Art=Host->GetWorld()->GetSubsystem<UTSAVArtNetOutput>();
	if(Art)
	{
		const auto& Route=Art->Settings();
		Note(FString::Printf(TEXT("Art-Net   /   %s     •     %s     •     Universes %d to %d"),
			Art->Sending()?TEXT("Sending"):TEXT("Off"),*Route.Adapter,Route.First,Route.First+Route.Count-1));
	}
	Note(TEXT("Apply settings and open a desk. Output arming stays in each desk."));
	Link(TEXT("Playback, MIDI and timecode"),TEXT("Timeline"),A::OpenTimeline);
	Link(TEXT("Video buses and sources"),TEXT("Video switcher"),A::SelectSwitcher);
	Link(TEXT("Operate a camera and record moves"),TEXT("Camera control"),A::CameraControl);
	Link(TEXT("Fixture addresses and modes"),TEXT("Light patch"),A::OpenLightPatch);
	Link(TEXT("Network adapter and destinations"),TEXT("Art-Net output"),A::ArtNetOutput);
}

void STSAVSettings::Open(Page Next)
{
	using namespace TSAVSettings;
	Active=Next;
	Body->ClearChildren();
	Scroll->ScrollToStart();
	switch(Next)
	{
	case Page::Project: DrawProject(); break;
	case Page::Graphics: DrawGraphics(); break;
	case Page::Viewer:
		Heading(TEXT("DESIGN CAMERA"));
		Slider(TEXT("Horizontal field of view"),Viewer.Fov,40,120,1,TEXT("°"));
		Slider(TEXT("Fly speed"),Viewer.Speed,100,20000,100,TEXT(" cm/s"));
		Slider(TEXT("Mouse sensitivity"),Viewer.Mouse);
		Slider(TEXT("Wheel zoom"),Viewer.Scroll);
		Switch(TEXT("Invert vertical look"),Viewer.bInvert);
		Note(TEXT("Wheel zooms in place. Hold Shift for fine zoom. Ctrl+0 resets the lens. Hold the right mouse button to fly and scroll to adjust speed."));
		Heading(TEXT("OVERLAYS"));
		Switch(TEXT("Cable paths in this session"),Event.bCable,TEXT("Hidden"),TEXT("Visible"));
		Note(TEXT("Hiding cables leaves their routes, assignments and lengths intact."));
		break;
	case Page::Blocking:
		Heading(TEXT("PERFORMER AND REHEARSAL CAMERA"));
		Slider(TEXT("Walking speed"),Blocking.Walk);
		Slider(TEXT("Free cam speed"),Blocking.Fly);
		Slider(TEXT("Mouse sensitivity"),Blocking.Mouse);
		Slider(TEXT("Right stick sensitivity"),Blocking.Stick);
		Switch(TEXT("Invert vertical look"),Blocking.bInvert);
		Heading(TEXT("CONTROL MODES"));
		Note(TEXT("Follow moves with the performer. Free cam parks the performer while you frame the shot. Lock the camera to walk the performer in that frame."));
		Row(TEXT("Follow / Free cam"),Text(Blocking.Hint(ETSAVBlockingKey::Camera),12,Mint,true));
		Row(TEXT("Move camera / move character"),Text(Blocking.Hint(ETSAVBlockingKey::Character),12,Mint,true));
		break;
	case Page::Camera:
		Heading(TEXT("CAMERA CONTROL    /    CONTROLLER"));
		Note(TEXT("Open Video > Camera control and choose Control camera. The right stick pans and tilts. These settings are separate from Blocking."));
		Row(TEXT("XInput controller"),Segments({TEXT("Auto"),TEXT("1"),TEXT("2"),TEXT("3"),TEXT("4")},
			[this]{return Camera.Slot+1;},[this](int32 I){Camera.Slot=I-1;}),381);
		Slider(TEXT("Stick dead zone"),Camera.Dead,.1f,.45f,.01f,TEXT(""));
		Note(TEXT("Leave sticks centered and triggers released when connecting. Raise the dead zone if an idle stick moves the shot."));
		Switch(TEXT("Left stick vertical / horizontal"),Camera.bSwapLeft,TEXT("Zoom / iris"),TEXT("Iris / zoom"));
		Switch(TEXT("Focus triggers   LT / RT"),Camera.bReverseFocus,TEXT("Near / far"),TEXT("Far / near"));
		Switch(TEXT("Invert tilt"),Camera.bInvertTilt);
		Heading(TEXT("SENSITIVITY"));
		Note(TEXT("Logarithmic sliders give you fine control down to 0.01%. LB slows the last control you moved and RB speeds it up. Four taps halve or double its speed."));
		CameraRate(TEXT("Pan"),Camera.Pan);
		CameraRate(TEXT("Tilt"),Camera.Tilt);
		CameraRate(TEXT("Zoom"),Camera.Zoom);
		CameraRate(TEXT("Iris"),Camera.Iris);
		CameraRate(TEXT("Manual focus"),Camera.Focus);
		break;
	case Page::Bindings:
		Body->AddSlot().AutoHeight().Padding(0,3,10,10)
		[Segments({TEXT("Blocking"),TEXT("3D viewer & editing")},[this]{return int32(bViewerKeys);},
			[this](int32 Choice){bViewerKeys=Choice==1;Open(Page::Bindings);})];
		Body->AddSlot().AutoHeight().Padding(0,0,10,0)
			[bViewerKeys?TSAVBindingRows::BuildViewer(Viewer):TSAVBindingRows::Build(Blocking)];
		break;
	case Page::Show: DrawShow(); break;
	default: break;
	}
}

void STSAVSettings::ResetPage()
{
	switch(Active)
	{
	case Page::Project:
		Event.Name=Initial.Name;
		Event.bFeet=true;
		Viewer.bBuilder=true;
		break;
	case Page::Graphics:
		Graphics.SetPreset(3);
		Graphics.Sync=false;
		Viewer.bSharpVideo=false;
		Graphics.Cap=0;
		Graphics.Scale=100;
		break;
	case Page::Viewer:
	{
		const auto Defaults=FTSAVViewerPreferences();
		Viewer.Speed=Defaults.Speed; Viewer.Fov=Defaults.Fov;
		Viewer.Mouse=Defaults.Mouse; Viewer.Scroll=Defaults.Scroll; Viewer.bInvert=false;
		Event.bCable=true;
		break;
	}
	case Page::Blocking:
		Blocking.Mouse=Blocking.Stick=Blocking.Fly=Blocking.Walk=1;
		Blocking.bInvert=false;
		break;
	case Page::Camera: Camera=FTSAVCameraPreferences(); break;
	case Page::Bindings:
		if(bViewerKeys) Viewer.ResetKeys(); else Blocking.ResetKeys();
		break;
	case Page::Show:
		Event.Input=Initial.Input; Event.Output=Initial.Output; Event.Rate=Initial.Rate;
		break;
	default: break;
	}
	Error.Reset();
	Open(Active);
}

bool STSAVSettings::Apply(TOptional<ETSAVMenuAction> Next)
{
	if(!Host.IsValid() || !Project.IsValid() || !Planning.IsValid() || !Timeline.IsValid())return false;
	if(Initial.Session!=Project->PlanSession || (Event.Name!=Initial.Name && Initial.Name!=Project->GetProjectName()))
	{
		Error=TEXT("The active project changed. Cancel and reopen Settings.");
		return false;
	}
	Event.Name=Event.Name.TrimStartAndEnd();
	if(Event.Name!=Initial.Name && !UTSAVProjectSubsystem::IsProjectNameValid(Event.Name,Error))
	{
		Open(Page::Project);
		return false;
	}
	const bool ChangePorts=Event.Input!=Initial.Input || Event.Output!=Initial.Output;
	if((ChangePorts || Event.Rate!=Initial.Rate) &&
		(Timeline->Playing() || Timeline->Chase() || Timeline->RecordingCamera() || Timeline->ControlledId().IsValid()))
	{
		Error=TEXT("Stop the timeline and disable timecode chase before changing show control.");
		return false;
	}
	const bool bSpeedChanged=Viewer.Speed!=FTSAVViewerPreferences::Get().Speed;
	Viewer.Save();
	Camera.Save();
	Blocking.Save();
	if(auto* U=GEngine->GetGameUserSettings())Graphics.Apply(*U,Original);
	if(auto* PC=Cast<ATSAVPlayerController>(Host->GetOwningPlayer())) PC->ApplyViewerPreferences(bSpeedChanged);
	if(Event.Name!=Initial.Name)Project->SetProjectName(Event.Name);
	if(Event.bFeet!=Initial.bFeet) TSAVUnits::SetFeet(Event.bFeet);
	if(Event.Input!=Initial.Input)Timeline->SelectPort(true,Event.Input);
	if(Event.Output!=Initial.Output)Timeline->SelectPort(false,Event.Output);
	if(Event.Rate!=Initial.Rate)Timeline->SetRate(Event.Rate);
	if(Event.bCable!=Initial.bCable && Event.bCable!=Planning->IsCableOverlayVisible())
	{
		Planning->ToggleOverlay();
		if(Host->CableToggle && Host->CableCaption)Host->UpdateCableToggle(*Host->CableToggle,*Host->CableCaption,false);
	}
	Host->RefreshShortcutLabels();
	Host->RefreshOutliner();
	auto* Main=Host.Get();
	Main->CloseSettings();
	if(Next.IsSet())Main->LightingAction(Next.GetValue());
	return true;
}

void UTSAVMainWidget::ShowSettings()
{
	auto* View=GetWorld()->GetGameViewport();
	if(!View || IsModalOpen() || IsPresenting() || IsExportingImage())return;
	SettingsOverlay=SNew(STSAVSettings).Owner(this);
	View->AddViewportWidgetContent(SettingsOverlay.ToSharedRef(),240);
	if(!FApp::IsUnattended())FSlateApplication::Get().SetKeyboardFocus(SettingsOverlay,EFocusCause::SetDirectly);
}

void UTSAVMainWidget::CloseSettings()
{
	if(!SettingsOverlay)return;
	if(auto* World=GetWorld())
		if(auto* View=World->GetGameViewport()) View->RemoveViewportWidgetContent(SettingsOverlay.ToSharedRef());
	SettingsOverlay.Reset();
	if(!FApp::IsUnattended() && FSlateApplication::IsInitialized())
		FSlateApplication::Get().SetUserFocusToGameViewport(0);
}

#if !UE_BUILD_SHIPPING
bool UTSAVMainWidget::ReviewSettings(int32 Step)
{
	using Page=TSAVSettings::EPage;
	using K=ETSAVViewerKey;
	if(Step==0) LightingAction(ETSAVMenuAction::Settings);
	auto Panel=SettingsOverlay;
	if(!Panel || !IsModalOpen())return false;
	if(Step<=1)return Panel->Active==Page::Project && Panel->Graphics.Scale>0.f;
	if(Step<=8)
	{
		Panel->bViewerKeys=Step==7;
		Panel->Open(Step==8?Page::Show:Step==7?Page::Bindings:Page(Step-1));
		return Panel->Body->GetChildren()->Num()>0;
	}
	if(!FApp::IsUnattended())return false;
	const FString Original=Panel->Event.Name;
	Panel->Viewer.ResetKeys();
	if(!Panel->Viewer.Assign(K::Frame,EKeys::Home) || Panel->Viewer.Key(K::Home)!=EKeys::F)return false;
	Panel->Graphics.SetPreset(1);
	Panel->Camera.Focus=1.5f;
	Panel->Event.Name=TEXT("Discarded");
	Panel->Cancel();
	if(IsModalOpen())return false;
	ShowSettings();
	Panel=SettingsOverlay;
	if(!Panel || Panel->Event.Name!=Original || Panel->Camera.Focus!=FTSAVCameraPreferences().Focus || Panel->Viewer.Key(K::Frame)!=EKeys::F)return false;
	Panel->Event.Name.Reset();
	if(Panel->Apply() || Panel->Error.IsEmpty())return false;
	Panel->ResetPage();
	if(Panel->Event.Name!=Original)return false;
	Panel->Viewer.Assign(K::Frame,EKeys::Home);
	Panel->Camera.Focus=1.5f;
	Panel->Blocking.Fly=2.f;
	Panel->Event.Rate=25;
	Panel->Graphics.Cap=60;
	Panel->Graphics.Scale=85;
	if(!Panel->Apply() || IsModalOpen())return false;
	ShowSettings();
	Panel=SettingsOverlay;
	const bool Passed=Panel && Panel->Camera.Focus==1.5f && Panel->Blocking.Fly==2.f && Panel->Event.Rate==25 &&
		Panel->Graphics.Cap==60 && Panel->Graphics.Scale==85 && Panel->Viewer.Key(K::Frame)==EKeys::Home &&
		Panel->Viewer.Key(K::Home)==EKeys::F;
	CloseSettings();
	return Passed;
}
#endif
