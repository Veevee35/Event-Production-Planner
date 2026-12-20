// Copyright TSAV. All Rights Reserved.
#include "Lighting/TSAVBasicLights.h"
#include "Components/PointLightComponent.h"
#include "Components/RectLightComponent.h"
#include "Components/SpotLightComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "UObject/ConstructorHelpers.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Dom/JsonObject.h"

ATSAVBasicPoint::ATSAVBasicPoint()
{
	SetupLamp(CreateDefaultSubobject<UPointLightComponent>(TEXT("Point")),FVector(12,12,12),TEXT("/Engine/BasicShapes/Sphere.Sphere"));
}
ATSAVBasicRect::ATSAVBasicRect()
{
	auto* Source=CreateDefaultSubobject<URectLightComponent>(TEXT("Panel"));
	Source->SetSourceWidth(60);
	Source->SetSourceHeight(30);
	SetupLamp(Source,FVector(5,60,30),TEXT("/Engine/BasicShapes/Cube.Cube"));
}
ATSAVBasicSpot::ATSAVBasicSpot()
{
	SetupLamp(CreateDefaultSubobject<USpotLightComponent>(TEXT("Spot")),FVector(26,18,18),TEXT("/Engine/BasicShapes/Cylinder.Cylinder"));
}

void ATSAVBasicLight::SetupLamp(ULocalLightComponent* InLamp, const FVector& Size, const TCHAR* Shape)
{
	Lamp=InLamp;
	SetRootComponent(Lamp);
	Lamp->SetMobility(EComponentMobility::Movable);
	Lamp->SetIntensityUnits(ELightUnits::Lumens);
	Lamp->SetAttenuationRadius(3000.f);
	Lamp->SetCastShadows(false);
	auto* Case=CreateDefaultSubobject<UStaticMeshComponent>(TEXT("Housing"));
	Case->SetupAttachment(Lamp);
	Case->SetMobility(EComponentMobility::Movable);
	ConstructorHelpers::FObjectFinder<UStaticMesh> Asset(Shape);
	if (Asset.Succeeded()) Case->SetStaticMesh(Asset.Object);
	if (Cast<USpotLightComponent>(InLamp))
	{
		Case->SetRelativeScale3D(FVector(Size.Z,Size.Y,Size.X)/100.);
		Case->SetRelativeRotation(FRotator(90,0,0));
	}
	else Case->SetRelativeScale3D(Size/100.);
	if (!IsA<ATSAVBasicPoint>()) Case->SetRelativeLocation(FVector(-Size.X*.5-.1,0,0));
	Case->SetCastShadow(false);
	Case->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
	Case->SetCollisionResponseToAllChannels(ECR_Ignore);
	Case->SetCollisionResponseToChannel(ECC_Visibility,ECR_Block);
}

void ATSAVBasicLight::OnConstruction(const FTransform& Transform)
{
	Super::OnConstruction(Transform);
	Refresh();
}
void ATSAVBasicLight::Refresh()
{
	if (!Lamp) return;
	Lamp->SetIntensity(20000.f*Level);
	Lamp->SetLightColor(RGB);
	if (auto* Spot=Cast<USpotLightComponent>(Lamp))
	{
		Spot->SetOuterConeAngle(FMath::Lerp(50.f,4.f,Zoom));
		Spot->SetInnerConeAngle(Spot->OuterConeAngle*FMath::Lerp(.1f,.95f,Focus));
	}
}

float ATSAVBasicLight::Read(FName Attribute) const
{
	if (Attribute==TEXT("Dimmer")) return Level;
	if (Attribute==TEXT("Zoom")) return Zoom;
	if (Attribute==TEXT("Focus")) return Focus;
	if (Attribute==TEXT("Red")) return RGB.R;
	if (Attribute==TEXT("Green")) return RGB.G;
	if (Attribute==TEXT("Blue")) return RGB.B;
	return 0.f;
}

void ATSAVBasicLight::Set(FName Attribute, float Value)
{
	if (!FMath::IsFinite(Value)) return;
	Value=FMath::Clamp(Value,0.f,1.f);
	if (Attribute==TEXT("Dimmer")) Level=Value;
	if (Attribute==TEXT("Zoom")) Zoom=Value;
	if (Attribute==TEXT("Focus")) Focus=Value;
	if (Attribute==TEXT("Red")) RGB.R=Value;
	if (Attribute==TEXT("Green")) RGB.G=Value;
	if (Attribute==TEXT("Blue")) RGB.B=Value;
	Refresh();
}
void ATSAVBasicLight::SetRGB(FLinearColor Value)
{
	RGB=Value.GetClamped();
	Refresh();
}

FString ATSAVBasicLight::CaptureTSAVState() const
{
	auto Json=MakeShared<FJsonObject>();
	for (FName Key : {TEXT("Dimmer"),TEXT("Zoom"),TEXT("Focus"),TEXT("Red"),TEXT("Green"),TEXT("Blue")})
		Json->SetNumberField(Key.ToString(), Read(Key));
	FString Output;
	FJsonSerializer::Serialize(Json,TJsonWriterFactory<>::Create(&Output));
	return Output;
}
bool ATSAVBasicLight::RestoreTSAVState(const FString& State)
{
	TSharedPtr<FJsonObject> Root;
	if (!FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(State),Root) || !Root) return false;
	TMap<FName,float> Values;
	for (FName Key : {TEXT("Dimmer"),TEXT("Zoom"),TEXT("Focus"),TEXT("Red"),TEXT("Green"),TEXT("Blue")})
	{
		double Value;
		if (!Root->TryGetNumberField(Key.ToString(),Value) || !FMath::IsFinite(Value) || Value<0 || Value>1) return false;
		Values.Add(Key,Value);
	}
	for (const auto& Pair : Values) Set(Pair.Key,Pair.Value);
	return true;
}
