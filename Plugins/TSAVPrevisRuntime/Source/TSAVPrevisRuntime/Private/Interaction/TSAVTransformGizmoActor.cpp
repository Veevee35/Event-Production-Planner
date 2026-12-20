// Copyright TSAV. All Rights Reserved.

#include "Interaction/TSAVTransformGizmoActor.h"

#include "Blueprint/WidgetLayoutLibrary.h"
#include "Camera/PlayerCameraManager.h"
#include "Components/SceneComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "GameFramework/PlayerController.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"
#include "UObject/ConstructorHelpers.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(TSAVTransformGizmoActor)

namespace TSAVTransformGizmo::Private
{
	const FName GizmoHandleTag(TEXT("TSAVGizmoHandle"));
	const FName ColorParameter(TEXT("Color"));
}

ATSAVTransformGizmoActor::ATSAVTransformGizmoActor()
{
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.TickGroup = TG_PostUpdateWork;
	SetActorEnableCollision(true);

	SceneRoot = CreateDefaultSubobject<USceneComponent>(TEXT("GizmoRoot"));
	SetRootComponent(SceneRoot);

	AxisX = CreateAxisHandle(TEXT("AxisX"));
	AxisY = CreateAxisHandle(TEXT("AxisY"));
	AxisZ = CreateAxisHandle(TEXT("AxisZ"));
	static ConstructorHelpers::FObjectFinder<UStaticMesh> Cone(TEXT("/Engine/BasicShapes/Cone.Cone"));
	static ConstructorHelpers::FObjectFinder<UStaticMesh> Sphere(TEXT("/Engine/BasicShapes/Sphere.Sphere"));
	static ConstructorHelpers::FObjectFinder<UStaticMesh> Cube(TEXT("/Engine/BasicShapes/Cube.Cube"));
	MoveTip = Cone.Object;
	RotateTip = Sphere.Object;
	ScaleTip = Cube.Object;
	Tips.Add(CreateAxisHandle(TEXT("AxisXTip")));
	Tips.Add(CreateAxisHandle(TEXT("AxisYTip")));
	Tips.Add(CreateAxisHandle(TEXT("AxisZTip")));
	UpdateHandleAppearance();
	SetActorHiddenInGame(true);
}

void ATSAVTransformGizmoActor::BeginPlay()
{
	Super::BeginPlay();
	const FLinearColor Colors[] = {
		FLinearColor(0.95f, 0.08f, 0.06f),
		FLinearColor(0.08f, 0.8f, 0.16f),
		FLinearColor(0.08f, 0.35f, 1.0f)
	};
	int32 Index = 0;
	for (UStaticMeshComponent* Axis : {AxisX.Get(), AxisY.Get(), AxisZ.Get()})
	{
		if (UMaterialInstanceDynamic* Material = Axis->CreateDynamicMaterialInstance(0))
		{
			Material->SetVectorParameterValue(TSAVTransformGizmo::Private::ColorParameter, Colors[Index]);
			Tips[Index]->SetMaterial(0, Material);
		}
		++Index;
	}
}

void ATSAVTransformGizmoActor::Tick(const float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	UpdateFromTarget();
}

void ATSAVTransformGizmoActor::SetTargetActor(AActor* Actor)
{
	TargetActor = Actor;
	SetActorHiddenInGame(!IsValid(Actor));
	SetActorEnableCollision(IsValid(Actor));
	UpdateFromTarget();
}

void ATSAVTransformGizmoActor::SetTransformMode(const ETSAVTransformMode NewMode)
{
	TransformMode = NewMode;
	UpdateHandleAppearance();
}

void ATSAVTransformGizmoActor::SetCoordinateSpace(const ETSAVCoordinateSpace NewSpace)
{
	CoordinateSpace = NewSpace;
	UpdateFromTarget();
}

bool ATSAVTransformGizmoActor::GetAxisForComponent(const UPrimitiveComponent* Component, int32& OutAxisIndex, FVector& OutWorldAxis) const
{
	if (Component == AxisX || Component == Tips[0])
	{
		OutAxisIndex = 0;
		OutWorldAxis = GetActorTransform().TransformVectorNoScale(FVector::XAxisVector).GetSafeNormal();
		return true;
	}
	if (Component == AxisY || Component == Tips[1])
	{
		OutAxisIndex = 1;
		OutWorldAxis = GetActorTransform().TransformVectorNoScale(FVector::YAxisVector).GetSafeNormal();
		return true;
	}
	if (Component == AxisZ || Component == Tips[2])
	{
		OutAxisIndex = 2;
		OutWorldAxis = GetActorTransform().TransformVectorNoScale(FVector::ZAxisVector).GetSafeNormal();
		return true;
	}
	return false;
}

void ATSAVTransformGizmoActor::UpdateFromTarget()
{
	AActor* Target = TargetActor.Get();
	if (!IsValid(Target))
	{
		SetActorHiddenInGame(true);
		SetActorEnableCollision(false);
		return;
	}

	// Keep handles legible at event scale and visible even if the pivot is inside a solid deck.
	// Only the handles are projected. Drag calculations use the original world-space pivot.
	FVector Origin = Target->GetActorLocation();
	double Scale = 1.0;
	const APlayerController* Controller = Cast<APlayerController>(GetOwner());
	if (Controller && Controller->PlayerCameraManager)
	{
		const APlayerCameraManager* Camera = Controller->PlayerCameraManager;
		const FVector Eye = Camera->GetCameraLocation();
		const double Depth = FVector::DotProduct(Origin - Eye, Camera->GetCameraRotation().Vector());
		if (Depth < 25.0)
		{
			SetActorHiddenInGame(true);
			SetActorEnableCollision(false);
			return;
		}
		int32 Width, Height;
		Controller->GetViewportSize(Width, Height);
		if (Width > 0)
		{
			const double HandleDepth = FMath::Min(120.0, 0.5 * Depth);
			Origin = Eye + (Origin - Eye) * (HandleDepth / Depth);
			const double WorldPerPixel = HandleDepth * 2 * FMath::Tan(FMath::DegreesToRadians(Camera->GetFOVAngle() * 0.5)) / Width;
			Scale = WorldPerPixel * UWidgetLayoutLibrary::GetViewportScale(this) * 1.1;
		}
	}
	SetActorHiddenInGame(false);
	SetActorEnableCollision(true);
	const bool bLocal = CoordinateSpace == ETSAVCoordinateSpace::Local || TransformMode == ETSAVTransformMode::Scale;
	const FRotator Rotation = bLocal ? Target->GetActorRotation() : FRotator::ZeroRotator;
	SetActorTransform(FTransform(Rotation, Origin, FVector(Scale)), false, nullptr, ETeleportType::TeleportPhysics);
}

void ATSAVTransformGizmoActor::UpdateHandleAppearance()
{
	const FVector ShaftScale = TransformMode == ETSAVTransformMode::Rotate ? FVector(0.065f, 0.065f, 0.75f) : FVector(0.08f, 0.08f, 1.0f);
	AxisX->SetRelativeLocation(FVector(50.0f, 0.0f, 0.0f));
	AxisX->SetRelativeRotation(FRotationMatrix::MakeFromZ(FVector::XAxisVector).Rotator());
	AxisX->SetRelativeScale3D(ShaftScale);
	AxisY->SetRelativeLocation(FVector(0.0f, 50.0f, 0.0f));
	AxisY->SetRelativeRotation(FRotationMatrix::MakeFromZ(FVector::YAxisVector).Rotator());
	AxisY->SetRelativeScale3D(ShaftScale);
	AxisZ->SetRelativeLocation(FVector(0.0f, 0.0f, 50.0f));
	AxisZ->SetRelativeRotation(FRotator::ZeroRotator);
	AxisZ->SetRelativeScale3D(ShaftScale);
	UStaticMesh* TipMesh = TransformMode == ETSAVTransformMode::Translate ? MoveTip.Get()
		: TransformMode == ETSAVTransformMode::Rotate ? RotateTip.Get() : ScaleTip.Get();
	const FVector TipScale = TransformMode == ETSAVTransformMode::Translate ? FVector(0.2, 0.2, 0.26) : FVector(0.16);
	int32 Index = 0;
	for (const UStaticMeshComponent* Axis : {AxisX.Get(), AxisY.Get(), AxisZ.Get()})
	{
		UStaticMeshComponent* Tip = Tips[Index++];
		Tip->SetStaticMesh(TipMesh);
		Tip->SetRelativeRotation(Axis->GetRelativeRotation());
		Tip->SetRelativeLocation(Axis->GetRelativeLocation() * (1.0 + ShaftScale.Z));
		Tip->SetRelativeScale3D(TipScale);
	}
}

UStaticMeshComponent* ATSAVTransformGizmoActor::CreateAxisHandle(const FName& Name)
{
	UStaticMeshComponent* Handle = CreateDefaultSubobject<UStaticMeshComponent>(Name);
	Handle->SetupAttachment(SceneRoot);
	Handle->ComponentTags.Add(TSAVTransformGizmo::Private::GizmoHandleTag);
	Handle->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
	Handle->SetCollisionObjectType(ECC_WorldDynamic);
	Handle->SetCollisionResponseToAllChannels(ECR_Ignore);
	Handle->SetCollisionResponseToChannel(ECC_Visibility, ECR_Block);
	Handle->SetGenerateOverlapEvents(false);
	Handle->SetCastShadow(false);
	Handle->SetHiddenInSceneCapture(true);
	Handle->SetRenderCustomDepth(true);
	Handle->SetCustomDepthStencilValue(251);

	static ConstructorHelpers::FObjectFinder<UStaticMesh> CylinderMesh(TEXT("/Engine/BasicShapes/Cylinder.Cylinder"));
	if (CylinderMesh.Succeeded())
	{
		Handle->SetStaticMesh(CylinderMesh.Object);
	}
	static ConstructorHelpers::FObjectFinder<UMaterialInterface> BasicMaterial(TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial"));
	if (BasicMaterial.Succeeded())
	{
		Handle->SetMaterial(0, BasicMaterial.Object);
	}
	return Handle;
}
