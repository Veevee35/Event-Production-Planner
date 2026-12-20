// Copyright TSAV. All Rights Reserved.
#include "Scene/TSAVBackdropWall.h"

#include "Components/InstancedStaticMeshComponent.h"
#include "Dom/JsonObject.h"
#include "Drape/TSAVDrape.h"
#include "Engine/StaticMesh.h"
#include "JsonObjectConverter.h"
#include "Scene/TSAVScenerySurface.h"
#include "UObject/ConstructorHelpers.h"

#if !UE_BUILD_SHIPPING
#include "Engine/World.h"
#include "Misc/ScopeExit.h"
#include "TSAVPrevisRuntime.h"
#endif

#include UE_INLINE_GENERATED_CPP_BY_NAME(TSAVBackdropWall)

ATSAVBackdropWall::ATSAVBackdropWall()
{
	bAudienceOrder=true;
	bUseFantekTowers = false;
	HeaderRig = FTSAVDrapeSpec().HeaderRig;
	HeaderAssembly.Create(*this, SupportFrame());

	static ConstructorHelpers::FObjectFinder<UStaticMesh> Cube(TEXT("/Engine/BasicShapes/Cube.Cube"));
	BaseRails = CreateDefaultSubobject<UInstancedStaticMeshComponent>(TEXT("LED ground rails"));
	BaseRails->SetupAttachment(GetRootComponent());
	BaseRails->SetMobility(EComponentMobility::Movable);
	BaseRails->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	BaseRails->SetGenerateOverlapEvents(false);
	BaseRails->SetCanEverAffectNavigation(false);
	BaseRails->SetStaticMesh(Cube.Object);
}

UInstancedStaticMeshComponent* ATSAVBackdropWall::GroundRails() const
{
	if (!Cast<UMaterialInstanceDynamic>(BaseRails->GetMaterial(0)))
		TSAVScenery::Tint(BaseRails,FColor(43,49,56),.3f);
	return BaseRails.Get();
}

bool ATSAVBackdropWall::ValidateHeader(const FTSAVF34Settings& Settings, float WallWidthCm, FString& Error)
{
	if (!ATSAVF34Rig::Validate(Settings,WallWidthCm,Error)) return false;
	const auto* Part = FTSAVF34Catalog::Find(Settings.SKU);
	if (Part && (Part->ArcDeg || Part->bCorner))
		Error = TEXT("Use automatic fit or straight F34 sections above the LED backdrop.");
	else if (Settings.Motor == TEXT("None"))
		Error = TEXT("Choose a motor for the flown LED backdrop.");
	else if (ATSAVF34Rig::SizeCm(Settings,WallWidthCm).Y + .01 < WallWidthCm)
		Error = TEXT("The F34 header is shorter than the backdrop. Add sections or choose automatic fit.");
	return Error.IsEmpty();
}

void ATSAVBackdropWall::SetHeaderRig(const FTSAVF34Settings& Settings)
{
	FString Error;
	if (ValidateHeader(Settings,0,Error)) HeaderRig = Settings;
}

double ATSAVBackdropWall::UpdateFlownHeader(FVector Center, double WidthCm)
{
	if (WidthCm <= 0. || !HeaderAssembly.Configure(HeaderRig,WidthCm,Center))
	{
		HeaderAssembly.Clear();
		SpanCm = SupportedWidthCm = 0.;
		return 0.;
	}
	SupportedWidthCm = WidthCm;
	SpanCm = ATSAVF34Rig::SizeCm(HeaderRig,WidthCm).Y;
	HeaderOffset = Center;
	// The planner and the cable endpoints resolve the same straight sections
	// without a wall-width argument. Save their actual fitted span in meters.
	if (HeaderRig.SKU == TEXT("AUTO")) HeaderRig.TargetM = SpanCm * .01;
	return SpanCm;
}

FTransform ATSAVBackdropWall::HeaderWorld() const
{
	return FTransform(HeaderOffset) * SupportFrame()->GetComponentTransform();
}

double ATSAVBackdropWall::StageRightTipY() const
{
	const auto Frame = HeaderWorld();
	return Frame.GetLocation().Y - FMath::Abs(Frame.GetUnitAxis(EAxis::Y).Y) * SpanCm * .5;
}

void ATSAVBackdropWall::AppendCeilingPicks(TArray<FVector>& Out) const
{
	if (SpanCm > 0.) HeaderAssembly.AppendCeilingPicks(SupportFrame()->GetComponentTransform(),Out);
	else Super::AppendCeilingPicks(Out);
}

void ATSAVBackdropWall::GetMotorPositions(TArray<FVector>& OutWorldCm) const
{
	if (SpanCm > 0.) FTSAVF34Assembly::MotorPositions(HeaderRig,HeaderWorld(),OutWorldCm);
	else OutWorldCm.Reset();
}

bool ATSAVBackdropWall::AppendFlownHeaderDevices(TArray<TSharedPtr<FJsonValue>>& Devices, const TSharedRef<FJsonObject>& Parent) const
{
	if (SpanCm <= 0.) return false;
	FTSAVF34Assembly::AppendPlannerDevices(Devices,Parent->GetStringField(TEXT("id")),Parent->GetStringField(TEXT("name")),
		HeaderRig,HeaderWorld(),Parent);
	FString Review;
	Parent->TryGetStringField(TEXT("review"),Review);
	// Later scale or cabinet edits can change the fit of a fixed-length header.
	if (SpanCm + .01 < SupportedWidthCm) Review += TEXT(" The F34 header is shorter than the edited backdrop.");
	if (HeaderRig.Picks > 1 && SpanCm * (1. - HeaderRig.EndInsetPercent * .02) / (HeaderRig.Picks - 1) < 52.)
		Review += TEXT(" Motor housings overlap. Check pickup spacing.");
	if (!Review.IsEmpty()) Parent->SetStringField(TEXT("review"),Review.TrimStart());
	return true;
}

void ATSAVBackdropWall::WriteSupportState(FJsonObject& Root) const
{
	Root.SetObjectField(TEXT("headerRig"),FJsonObjectConverter::UStructToJsonObject(HeaderRig));
}

bool ATSAVBackdropWall::ReadSupportState(const FJsonObject& Root)
{
	if (!Root.HasField(TEXT("headerRig"))) return true;
	const TSharedPtr<FJsonObject>* Json = nullptr;
	FTSAVF34Settings Restored;
	FString Error;
	if (!Root.TryGetObjectField(TEXT("headerRig"),Json) || !Json || !Json->IsValid() ||
		!FJsonObjectConverter::JsonObjectToUStruct(Json->ToSharedRef(),&Restored,0,0,true) ||
		!ValidateHeader(Restored,0,Error)) return false;
	HeaderRig = Restored;
	return true;
}

#if !UE_BUILD_SHIPPING
bool ATSAVBackdropWall::ValidateBackdropRig(UWorld* World, FString& Error)
{
	auto Fail = [&](const TCHAR* Reason) { Error = Reason; return false; };
	FActorSpawnParameters Params;
	Params.ObjectFlags |= RF_Transient;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	const FTransform Pose(FRotator(0,180,0),FVector(95,31,275));
	auto* Wall = World->SpawnActor<ATSAVBackdropWall>(StaticClass(),Pose,Params);
	if (!Wall) return Fail(TEXT("Cannot create the backdrop test wall."));
	ON_SCOPE_EXIT { Wall->Destroy(); };

	FTSAVLEDShape Shape;
	Shape.Columns=6;
	Shape.Rows=3;
	Shape.PanelEdgeStyles.Init(ETSAVLEDPanelEdgeStyle::Square,18);
	for (int32 I : {8,9,12,13,14,15,16,17}) Shape.PanelEdgeStyles[I]=ETSAVLEDPanelEdgeStyle::Disabled;
	Shape.ApplyShape(*Wall);
	Wall->RebuildPanelLayout();
	const FString OnDeck = Wall->CaptureTSAVState();
	if (Wall->BaseRails->GetInstanceCount()!=4 || Wall->PanelLinks.Num()!=10)
		return Fail(TEXT("Check base rails under occupied cabinets and the opening."));

	FTSAVF34Settings Spec = Wall->GetHeaderRig();
	Spec.SKU=TEXT("SQ-4112");
	Spec.Picks=3;
	Spec.EndInsetPercent=12.5f;
	if (ValidateHeader(Spec,300,Error)) return Fail(TEXT("Undersized F34 sections were accepted."));
	Spec.Count=2;
	if (!ValidateHeader(Spec,300,Error)) return false;
	Wall->SetHeaderRig(Spec);
	Wall->bFlown=true;
	Wall->RebuildPanelLayout();
	const FString Flown = Wall->CaptureTSAVState();
	TArray<FVector> Eyes, Motors;
	if (!Wall->RestoreTSAVState(OnDeck)) return Fail(TEXT("Cannot restore the deck backdrop."));
	Wall->AppendCeilingPicks(Eyes);
	Wall->GetMotorPositions(Motors);
	if (!Eyes.IsEmpty() || !Motors.IsEmpty() || Wall->BaseRails->GetInstanceCount()!=4)
		return Fail(TEXT("Deck backdrop retained suspension hardware."));
	if (!Wall->RestoreTSAVState(Flown) || Wall->GetHeaderRig().SKU!=Spec.SKU ||
		Wall->GetHeaderRig().Count!=2 || Wall->BaseRails->GetInstanceCount()!=0)
		return Fail(TEXT("Backdrop support did not survive state restore."));

	const ATSAVLEDWall* Screen = Wall;
	Screen->AppendCeilingPicks(Eyes);
	Wall->GetMotorPositions(Motors);
	if (Eyes.Num()!=3 || Motors.Num()!=3 || !FMath::IsNearlyEqual(Wall->StageRightTipY(),-169.,.05))
		return Fail(TEXT("Unexpected backdrop pickups or stage-right tip."));
	for (int32 I=0; I<3; ++I)
		if (!Eyes[I].Equals(Motors[I]+FVector(0,0,34.5),.05) ||
			!FMath::IsNearlyEqual(Motors[I].Y,181.-150.*I,.05))
			return Fail(TEXT("Backdrop motor endpoints and ceiling chains disagree."));
	auto Parent=MakeShared<FJsonObject>();
	Parent->SetStringField(TEXT("id"),TEXT("backdrop"));
	Parent->SetStringField(TEXT("name"),TEXT("Backdrop QA"));
	TArray<TSharedPtr<FJsonValue>> Devices;
	Screen->AppendSupportDevices(Devices,Parent);
	int32 Sections=0, Hoists=0, Bars=0;
	for (const auto& Device:Devices)
	{
		const auto& Part=Device->AsObject();
		const FString Category=Part->GetStringField(TEXT("category"));
		const int32 Qty=FMath::RoundToInt(Part->GetNumberField(TEXT("qty")));
		if (Category==TEXT("Truss Section")) Sections+=Qty;
		if (Category==TEXT("Hoist")) Hoists+=Qty;
		if (Part->GetStringField(TEXT("key")).StartsWith(TEXT("led:flybar:"))) Bars+=Qty;
	}
	if (Sections!=2 || Hoists!=3 || Bars!=6 || !Parent->HasField(TEXT("rig")) ||
		Parent->GetArrayField(TEXT("supportPoints")).Num()!=3)
		return Fail(TEXT("Backdrop planner inventory or pickups differ from the modeled header."));
	Wall->bFlown=false;
	Wall->bUseFantekTowers=true;
	for (const bool bBlack : {true,false})
	{
		Spec.bBlack=bBlack;
		Wall->SetHeaderRig(Spec);
		Wall->RebuildPanelLayout();
		if (!Wall->RestoreTSAVState(Wall->CaptureTSAVState()) || !Wall->bUseFantekTowers ||
			Wall->GetHeaderRig().bBlack!=bBlack) return Fail(TEXT("Backdrop tower finish restore."));
		Devices.Reset();
		Screen->AppendSupportDevices(Devices,Parent);
		bool bHasTruss=false;
		for (const auto& Device:Devices)
		{
			const auto Key=Device->AsObject()->GetStringField(TEXT("key"));
			if (!Key.StartsWith(TEXT("f34:"))) continue;
			bHasTruss=true;
			if (Key.EndsWith(TEXT(" (black)"))!=bBlack) return Fail(TEXT("Backdrop tower finish inventory."));
		}
		if (!bHasTruss) return Fail(TEXT("Backdrop tower header missing."));
	}
	Error.Reset();
	UE_LOG(LogTSAVPrevisRuntime,Display,TEXT("TSAV_BACKDROP_RIG_SUCCESS"));
	return true;
}
#endif
