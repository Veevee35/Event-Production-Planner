// Copyright TSAV. All Rights Reserved.
#include "Video/TSAVConfidenceMonitor.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Components/WidgetComponent.h"
#include "Styling/CoreStyle.h"
#include "Widgets/Text/STextBlock.h"
#include "Widgets/Layout/SScaleBox.h"
#include "Widgets/SBoxPanel.h"
#include "Dom/JsonObject.h"
#include "Engine/StaticMesh.h"
#include "ProceduralMeshComponent.h"
#include "Scene/TSAVScenerySurface.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"
#include "UObject/ConstructorHelpers.h"

namespace TSAVConfidencePrivate
{
    // One set of dimensions drives the start map, actual geometry and patch point.
    struct FPanel
    {
        const FRotator Tilt = FRotator(45, 0, 0);
        double Width, Height;
        FVector Envelope, Centre;

        explicit FPanel(float Inches)
        {
            const double Unit = Inches * 2.54 / FMath::Sqrt(16. * 16. + 9. * 9.);
            Width = Unit * 16;
            Height = Unit * 9;
            // Include the 1.25 cm bezel on each side and the full 5.4 cm chassis.
            const double Span = (Height + 2.5 + 5.4) * FMath::Sqrt(.5);
            Envelope = FVector(Span + 5, Width + 2.5, Span + 5.5);
            Centre = FVector(0, 0, 5.5 + Span * .5);
        }

        FVector Local(double X, double Y, double Z) const { return Centre + Tilt.RotateVector(FVector(X, Y, Z)); }
        FVector Inputs() const { return Local(-7.1, 0, -.14 * Height); }
    };
}

ATSAVConfidenceMonitor::ATSAVConfidenceMonitor()
{
    bUseCanvasMapping = false;
    SubpixelLayout = ETSAVLEDSubpixelLayout::None;
    EmissiveStrength = 1.3f;

    // Use an explicit UV plane so that notes read left-to-right from the stage.
    DisplaySurface->SetVisibility(false);
    DisplaySurface->SetHiddenInGame(true);
    DisplaySurface->SetRelativeScale3D(FVector::ZeroVector);
    Glass = CreateDefaultSubobject<UProceduralMeshComponent>(TEXT("Monitor glass"));
    Glass->SetupAttachment(SceneRoot);
    Glass->SetCastShadow(false);
    Glass->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    Glass->SetCanEverAffectNavigation(false);

    static ConstructorHelpers::FObjectFinder<UStaticMesh> Cube(TEXT("/Engine/BasicShapes/Cube.Cube"));
    static ConstructorHelpers::FObjectFinder<UStaticMesh> Cylinder(TEXT("/Engine/BasicShapes/Cylinder.Cylinder"));
    auto Batch = [this](FName Name, UStaticMesh* Mesh, bool bSelectable)
    {
        auto* Component = CreateDefaultSubobject<UInstancedStaticMeshComponent>(Name);
        Component->SetupAttachment(SceneRoot);
        Component->SetStaticMesh(Mesh);
        Component->SetMobility(EComponentMobility::Movable);
        Component->SetCollisionProfileName(TEXT("BlockAll"));
        Component->SetCollisionEnabled(bSelectable ? ECollisionEnabled::QueryOnly : ECollisionEnabled::NoCollision);
        Component->SetGenerateOverlapEvents(false);
        Component->SetCanEverAffectNavigation(false);
        return Component;
    };
    Chassis = Batch(TEXT("Enclosure"), Cube.Object, true);
    Trim = Batch(TEXT("Trim"), Cube.Object, false);
    Stand = Batch(TEXT("Floor stand"), Cube.Object, true);
    Pivot = Batch(TEXT("Hinge"), Cylinder.Object, false);
}

void ATSAVConfidenceMonitor::OnConstruction(const FTransform& Transform)
{
    Super::OnConstruction(Transform);
    Configure(DiagonalInches);
}

void ATSAVConfidenceMonitor::OnDisplayMaterialUpdated(UMaterialInterface* Material)
{
    Super::OnDisplayMaterialUpdated(Material);
    if (Glass) Glass->SetMaterial(0, Material);
}

FVector ATSAVConfidenceMonitor::SizeCm(float InDiagonalInches)
{
    return TSAVConfidencePrivate::FPanel(FMath::Clamp(InDiagonalInches, 32.f, 85.f)).Envelope;
}

FVector ATSAVConfidenceMonitor::CableWorld() const
{
    return GetActorTransform().TransformPosition(TSAVConfidencePrivate::FPanel(DiagonalInches).Inputs());
}

bool ATSAVConfidenceMonitor::Configure(float InDiagonalInches)
{
    if (!FMath::IsFinite(InDiagonalInches) || InDiagonalInches < 32 || InDiagonalInches > 85) return false;
    DiagonalInches = InDiagonalInches;
    if (SpeakerOverlay) RefreshSpeaker();
    const TSAVConfidencePrivate::FPanel Panel(DiagonalInches);
    const double W = Panel.Width, H = Panel.Height;
    Glass->SetRelativeLocationAndRotation(Panel.Centre, Panel.Tilt);
    const TArray<FVector> Vertices = {
        FVector(2.4, W*.5, H*.5), FVector(2.4, -W*.5, H*.5),
        FVector(2.4, -W*.5, -H*.5), FVector(2.4, W*.5, -H*.5)
    };
    const TArray<int32> Triangles = {0, 2, 1, 0, 3, 2};
    const TArray<FVector2D> UVs = {FVector2D(0, 0), FVector2D(1, 0), FVector2D(1, 1), FVector2D(0, 1)};
    TArray<FVector> Normals;
    TArray<FLinearColor> Colors;
    TArray<FProcMeshTangent> Tangents;
    Normals.Init(FVector::ForwardVector, 4);
    Colors.Init(FLinearColor::White, 4);
    Tangents.Init(FProcMeshTangent(-FVector::RightVector, false), 4);
    Glass->CreateMeshSection_LinearColor(0, Vertices, Triangles, Normals, UVs, Colors, Tangents, false);
    Glass->SetMaterial(0, DisplaySurface->GetMaterial(0));

    Chassis->ClearInstances();
    Trim->ClearInstances();
    Stand->ClearInstances();
    Pivot->ClearInstances();
    TSAVScenery::Tint(Chassis, FColor(36, 41, 47), .24f);
    TSAVScenery::Tint(Trim, FColor(12, 16, 21), .2f);
    TSAVScenery::Tint(Stand, FColor(51, 59, 68), .25f);
    TSAVScenery::Tint(Pivot, FColor(105, 117, 127), .3f);
    auto Part = [](UInstancedStaticMeshComponent* Mesh, FVector Position, FVector Size, FRotator Rotation = FRotator::ZeroRotator)
    {
        Mesh->AddInstance(FTransform(Rotation, Position, Size * .01));
    };
    Part(Chassis, Panel.Local(-.3, 0, 0), FVector(4.8, W+2.5, H+2.5), Panel.Tilt);
    Part(Chassis, Panel.Local(-4.7, 0, 0), FVector(4, W*.6, H*.52), Panel.Tilt);
    Part(Trim, Panel.Local(-6.9, 0, -.14*H), FVector(.4, 16, 4), Panel.Tilt);
    Part(Pivot, Panel.Local(-7.45, -4.5, -.14*H), FVector(1.5, 1.5, .7), FRotator(Panel.Tilt.Pitch+90, 0, 0));
    Part(Stand, Panel.Local(-7.3, 3.5, -.14*H), FVector(.4, 4, 2.3), Panel.Tilt);
    Part(Trim, Panel.Local(-7.55, 3.5, -.14*H), FVector(.1, 3.4, 1.6), Panel.Tilt);
    for (int32 I = -7; I <= 7; ++I)
    {
        Part(Trim, Panel.Local(-6.8, I*W*.025, .16*H), FVector(.2, .6, H*.09), Panel.Tilt);
    }

    // Braced sled with non-slip pads and a common tilt axis behind the panel.
    const double RailY = W*.22, FootX = Panel.Envelope.X*.5 - 4;
    Part(Pivot, Panel.Local(-7.7, 0, .03*H), FVector(3.4, 3.4, 2*RailY+4), FRotator(0, 0, 90));
    Part(Stand, FVector(-FootX, 0, 2.4), FVector(2.6, 2*RailY-3.5, 2.6));
    for (double Sign : {-1., 1.})
    {
        Part(Trim, Panel.Local(2.4, 0, Sign*(H*.5+.625)), FVector(.6, W+2.5, 1.25), Panel.Tilt);
        Part(Trim, Panel.Local(2.4, Sign*(W*.5+.625), 0), FVector(.6, 1.25, H), Panel.Tilt);
        const double Y = Sign * RailY;
        Part(Stand, FVector(0, Y, 2.4), FVector(Panel.Envelope.X, 3.5, 2.6));
        const FVector Top = Panel.Local(-7.7, Y, .03*H);
        for (double End : {-1., 1.})
        {
            const FVector Foot(End*FootX, Y, 3.6);
            Part(Trim, FVector(Foot.X, Y, .55), FVector(6, 3.7, 1.1));
            Part(Stand, (Top+Foot)*.5, FVector((Top-Foot).Size(), 2, 2), (Top-Foot).Rotation());
        }
    }
    return true;
}


double ATSAVConfidenceMonitor::RemainingSeconds() const
{
	return bTiming ? Deadline-FPlatformTime::Seconds() : HeldSeconds;
}

FString ATSAVConfidenceMonitor::SpeakerClock() const
{
	if (!bHasTimer) return TEXT("Speaker");
	const double Left=RemainingSeconds();
	const int32 T=FMath::CeilToInt(FMath::Min(FMath::Abs(Left),359999.));
	return FString::Printf(TEXT("%s%02d:%02d"),Left<0.?TEXT("+"):TEXT(""),T/60,T%60);
}

void ATSAVConfidenceMonitor::StartSpeaker(int32 Seconds)
{
	HeldSeconds=FMath::Clamp(Seconds,1,86400);
	Deadline=FPlatformTime::Seconds()+HeldSeconds;
	bTiming=bHasTimer=true;
	RefreshSpeaker();
}

void ATSAVConfidenceMonitor::PauseSpeaker()
{
	if (!bHasTimer) return;
	if (bTiming) HeldSeconds=RemainingSeconds();
	else Deadline=FPlatformTime::Seconds()+HeldSeconds;
	bTiming=!bTiming;
}

void ATSAVConfidenceMonitor::ExtendSpeaker(int32 Seconds)
{
	if (!bHasTimer) return;
	HeldSeconds=FMath::Min(RemainingSeconds()+Seconds,86400.);
	if (bTiming) Deadline=FPlatformTime::Seconds()+HeldSeconds;
}

void ATSAVConfidenceMonitor::PromptSpeaker(const FString& Message)
{
	Prompt=Message.TrimStartAndEnd().Left(96);
	RefreshSpeaker();
}

void ATSAVConfidenceMonitor::ClearSpeaker()
{
	Prompt.Reset();
	bTiming=bHasTimer=false;
	HeldSeconds=Deadline=0.;
	RefreshSpeaker();
}

void ATSAVConfidenceMonitor::RefreshSpeaker()
{
	if (!SpeakerActive())
	{
		if (SpeakerOverlay)
		{
			SpeakerOverlay->DestroyComponent();
			SpeakerOverlay=nullptr;
		}
		return;
	}
	if (!SpeakerOverlay)
	{
		// Draw a separate in-world layer. Captures, IMAG and switcher inputs still
		// see the underlying confidence feed and never the speaker's private cues.
		SpeakerOverlay=NewObject<UWidgetComponent>(this,NAME_None,RF_Transient);
		SpeakerOverlay->SetupAttachment(Glass);
		SpeakerOverlay->SetWidgetSpace(EWidgetSpace::World);
		SpeakerOverlay->SetDrawSize(FVector2D(1280,180));
		SpeakerOverlay->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		SpeakerOverlay->SetCanEverAffectNavigation(false);
		SpeakerOverlay->SetCastShadow(false);
		SpeakerOverlay->SetHiddenInSceneCapture(true);
		SpeakerOverlay->SetVisibleInRayTracing(false);
		SpeakerOverlay->bVisibleInReflectionCaptures=false;
		SpeakerOverlay->SetWindowFocusable(false);
		SpeakerOverlay->SetRedrawTime(.1f);
		SpeakerOverlay->SetBlendMode(EWidgetBlendMode::Opaque);
		SpeakerOverlay->SetBackgroundColor(FLinearColor(.008f,.015f,.024f));
		const TWeakObjectPtr<ATSAVConfidenceMonitor> Self(this);
		SpeakerOverlay->SetSlateWidget(SNew(SHorizontalBox)
			+SHorizontalBox::Slot().FillWidth(.32f).VAlign(VAlign_Center).Padding(14)
				[SNew(SScaleBox).Stretch(EStretch::ScaleToFit)
					[SNew(STextBlock).Font(FCoreStyle::GetDefaultFontStyle("Bold",60))
						.ColorAndOpacity_Lambda([Self]{return FSlateColor(Self.IsValid() && Self->IsOverrun()?
							FLinearColor(1.f,.065f,.04f):FLinearColor(.22f,1.f,.75f));})
						.Text_Lambda([Self]{return Self.IsValid()?FText::FromString(Self->SpeakerClock()):FText::GetEmpty();})]]
			+SHorizontalBox::Slot().FillWidth(.68f).VAlign(VAlign_Center).Padding(10)
				[SNew(SScaleBox).Stretch(EStretch::ScaleToFit)
					[SNew(STextBlock).Font(FCoreStyle::GetDefaultFontStyle("Bold",36))
						.WrapTextAt(830.f).WrappingPolicy(ETextWrappingPolicy::AllowPerCharacterWrapping)
						.ColorAndOpacity(FLinearColor::White)
						.Text_Lambda([Self]{return Self.IsValid()?FText::FromString(Self->SpeakerPrompt()):FText::GetEmpty();})]]);
		SpeakerOverlay->RegisterComponent();
	}
	const TSAVConfidencePrivate::FPanel Panel(DiagonalInches);
	SpeakerOverlay->SetRelativeScale3D(FVector(Panel.Width/1280.));
	SpeakerOverlay->SetRelativeLocation(FVector(2.6,0,-.375*Panel.Height));
}

#if !UE_BUILD_SHIPPING
bool ATSAVConfidenceMonitor::VerifySpeaker()
{
	StartSpeaker(60);
	ExtendSpeaker(120);
	PromptSpeaker(TEXT("Wrap after this slide."));
	const bool bPrivate=SpeakerOverlay && SpeakerOverlay->bHiddenInSceneCapture &&
		RemainingSeconds()>175. && RemainingSeconds()<=180. && Prompt==TEXT("Wrap after this slide.");
	PauseSpeaker();
	const double Hold=RemainingSeconds();
	ExtendSpeaker(-200);
	const bool bOver=IsOverrun() && SpeakerClock().StartsWith(TEXT("+")) && RemainingSeconds()==Hold-200.;
	PauseSpeaker();
	ClearSpeaker();
	return bPrivate && bOver && !SpeakerActive() && !SpeakerOverlay;
}
#endif

FString ATSAVConfidenceMonitor::CaptureTSAVState() const
{
    const auto Root = MakeShared<FJsonObject>();
    Root->SetNumberField(TEXT("diagonal"), DiagonalInches);
    Root->SetStringField(TEXT("media"), Super::CaptureTSAVState());
    FString Result;
    FJsonSerializer::Serialize(Root, TJsonWriterFactory<>::Create(&Result));
    return Result;
}

bool ATSAVConfidenceMonitor::RestoreTSAVState(const FString& State)
{
    TSharedPtr<FJsonObject> Root;
    double Inches;
    FString Media;
    return FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(State), Root) && Root.IsValid()
        && Root->TryGetNumberField(TEXT("diagonal"), Inches) && Inches >= 32 && Inches <= 85
        && Root->TryGetStringField(TEXT("media"), Media) && Super::RestoreTSAVState(Media)
        && Configure(static_cast<float>(Inches));
}
