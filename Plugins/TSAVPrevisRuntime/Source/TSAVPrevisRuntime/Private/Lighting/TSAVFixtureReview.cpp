// Copyright TSAV. All Rights Reserved.
// Development package only. This exercises the cooked catalog and runtime actors
// without sending packets, altering asset patches or opening a user's project.
#if !UE_BUILD_SHIPPING

#include "TSAVPrevisRuntime.h"
#include "TSAVDMXFixture.h"
#include "Lighting/TSAVArtChannels.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "Components/PointLightComponent.h"
#include "Components/SceneCaptureComponent2D.h"
#include "Components/SpotLightComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Containers/Ticker.h"
#include "Engine/Engine.h"
#include "Engine/StaticMesh.h"
#include "Engine/TextureRenderTarget2D.h"
#include "Engine/World.h"
#include "Game/DMXComponent.h"
#include "HAL/FileManager.h"
#include "HAL/IConsoleManager.h"
#include "ImageUtils.h"
#include "Library/DMXEntityFixturePatch.h"
#include "Library/DMXEntityFixtureType.h"
#include "Library/DMXImportGDTF.h"
#include "Materials/Material.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Misc/App.h"
#include "Misc/CommandLine.h"
#include "Misc/FileHelper.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"
#include "ProceduralMeshComponent.h"
#include "UObject/StrongObjectPtr.h"

namespace TSAVFixtureReview
{
constexpr int32 Side = 8, Tile = 176, Width = Side * Tile, PerPage = Side * Side;

static FString Quote(const FString& Value)
{
	return TEXT("\"") + Value.Replace(TEXT("\""), TEXT("\"\"")).Replace(TEXT("\r"), TEXT(" ")).Replace(TEXT("\n"), TEXT(" ")) + TEXT("\"");
}

static FString EscapeHTML(const FString& Value)
{
	return Value.Replace(TEXT("&"), TEXT("&amp;")).Replace(TEXT("<"), TEXT("&lt;")).Replace(TEXT(">"), TEXT("&gt;"));
}

// One new fixture per profile prevents any last programmer values from crossing
// between profiles. The scene capture and its light can be reused across frames.
struct FReview
{
	const FString Directory = FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("FixtureReview"));
	const bool bSheets = FParse::Param(FCommandLine::Get(), TEXT("TSAVFixtureSheets"));
	TStrongObjectPtr<UTSAVDMXFixtureCatalog> Catalog;
	TWeakObjectPtr<UWorld> World;
	TWeakObjectPtr<ATSAVDMXFixture> Current;
	USceneCaptureComponent2D* Camera = nullptr;
	UPointLightComponent* Fill = nullptr;
	UPointLightComponent* KeyLight = nullptr;
	UStaticMeshComponent* Backdrop = nullptr;
	TArray<FColor> Sheet;
	TSet<int32> Occupied;
	TSet<FName> Ids;
	TSet<FGuid> Types;
	TSet<FName> Sources;
	TArray<FString> Errors, Notes;
	FString Cards;
	FString CSV = TEXT("Index,Definition,Make,Model,Mode,Universe,Address,Channels,Embedded,Primitive,SafeMode,InvalidSource,VisibleParts,RepeatedLenses,Xcm,Ycm,Zcm,PanTravel,TiltTravel,Sheet,Row,Column,Errors,Review,PatchUniverse,PatchStart,PatchEnd,PatchChannels,ModeChannels,OutputIssue\r\n");
	FString PartCSV = TEXT("Index,Definition,Role,Mesh,ScaleX,ScaleY,ScaleZ,PivotXcm,PivotYcm,PivotZcm,CenterXcm,CenterYcm,CenterZcm,SizeXcm,SizeYcm,SizeZcm\r\n");
	FVector Size = FVector::ZeroVector;
	int32 DMXReady = 0, DMXSkipped = 0;
	int32 Index = 0, Failures = 0, NumParts = 0, TotalParts = 0, Fallbacks = 0, SafeModes = 0, Invalid = 0, Embedded = 0;
	int32 Retry = 0;
	int32 Warmup = 0;
	int32 RepeatedFixtures = 0, RepeatedLenses = 0;
	bool bOutputOK = true;

	bool Start(UWorld* GameWorld)
	{
		World = GameWorld;
		Catalog.Reset(Cast<UTSAVDMXFixtureCatalog>(UTSAVDMXFixtureCatalog::DefaultCatalogPath.TryLoad()));
		if (!Catalog.IsValid() || Catalog->Fixtures.IsEmpty() || !IFileManager::Get().MakeDirectory(*Directory, true))
		{
			UE_LOG(LogTSAVPrevisRuntime, Error, TEXT("Catalog missing, empty or output directory unavailable: %s"), *Directory);
			return false;
		}
		UE_LOG(LogTSAVPrevisRuntime, Display, TEXT("Fixture review: %d profiles, sheets=%d, folder=%s"), Catalog->Fixtures.Num(), bSheets, *Directory);
		FARFilter Filter;
		Filter.PackagePaths.Add(TEXT("/Game/DMX/GDTF_Fixtures"));
		Filter.bRecursivePaths = true;
		Filter.ClassPaths.Add(UDMXImportGDTF::StaticClass()->GetClassPathName());
		TArray<FAssetData> Profiles;
		FModuleManager::LoadModuleChecked<FAssetRegistryModule>(TEXT("AssetRegistry")).Get().GetAssets(Filter, Profiles);
		for (const FAssetData& Profile : Profiles) Sources.Add(Profile.PackageName);
		UE_LOG(LogTSAVPrevisRuntime, Display, TEXT("Fixture source registry: %d"), Sources.Num());
		if (!bSheets) return true;
		if (!FApp::CanEverRender() || FParse::Param(FCommandLine::Get(), TEXT("NullRHI"))) return false;
		AActor* Rig = GameWorld->SpawnActor<AActor>();
		if (!Rig) return false;
		Camera = NewObject<USceneCaptureComponent2D>(Rig);
		Rig->SetRootComponent(Camera);
		Camera->bCaptureEveryFrame = false;
		Camera->bCaptureOnMovement = false;
		Camera->PrimitiveRenderMode = ESceneCapturePrimitiveRenderMode::PRM_UseShowOnlyList;
		Camera->CaptureSource = ESceneCaptureSource::SCS_FinalColorLDR;
		Camera->FOVAngle = 32;
		Camera->bOverride_CustomNearClippingPlane = true;
		Camera->CustomNearClippingPlane = .5f;
		Camera->ShowFlags.SetAtmosphere(false);
		Camera->ShowFlags.SetFog(false);
		Camera->ShowFlags.SetTemporalAA(false);
		Camera->ShowFlags.SetAntiAliasing(false);
		auto& PP = Camera->PostProcessSettings;
		PP.bOverride_AutoExposureMethod = true;
		PP.AutoExposureMethod = AEM_Manual;
		PP.bOverride_AutoExposureApplyPhysicalCameraExposure = true;
		PP.AutoExposureApplyPhysicalCameraExposure = false;
		PP.bOverride_AutoExposureBias = true;
		PP.AutoExposureBias = 0;
		auto* Target = NewObject<UTextureRenderTarget2D>(Rig);
		Target->RenderTargetFormat = RTF_RGBA8;
		Target->TargetGamma = 2.2f;
		Target->ClearColor = FLinearColor::Black;
		Target->InitAutoFormat(Tile, Tile);
		Camera->TextureTarget = Target;
		Camera->RegisterComponent();
		// Use an actual unlit panel behind the subject. This keeps black
		// surfaces and openings intact without a color-key postprocess.
		auto* Cube = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube"));
		auto* Unlit = LoadObject<UMaterialInterface>(nullptr, TEXT("/Engine/EngineMaterials/EmissiveMeshMaterial.EmissiveMeshMaterial"));
		if (!Cube || !Unlit) return false;
		auto* Slate = UMaterialInstanceDynamic::Create(Unlit, Rig);
		Slate->SetVectorParameterValue(TEXT("Color"), FLinearColor(.16f, .22f, .30f));
		Backdrop = NewObject<UStaticMeshComponent>(Rig);
		Backdrop->SetupAttachment(Camera);
		Backdrop->SetMobility(EComponentMobility::Movable);
		Backdrop->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Backdrop->SetCastShadow(false);
		Backdrop->SetStaticMesh(Cube);
		Backdrop->SetMaterial(0, Slate);
		Backdrop->RegisterComponent();
		const auto MakeLight = [this, Rig](float Strength)
		{
			auto* Light = NewObject<UPointLightComponent>(Rig);
			Light->SetupAttachment(Camera);
			Light->SetMobility(EComponentMobility::Movable);
			Light->SetCastShadows(false);
			Light->bAllowMegaLights = false;
			Light->SetUseInverseSquaredFalloff(false);
			Light->SetLightFalloffExponent(2);
			Light->SetIntensity(Strength);
			Light->RegisterComponent();
			return Light;
		};
		Fill = MakeLight(5);
		KeyLight = MakeLight(8);
		return true;
	}

	void CheckPatch(const FTSAVDMXFixtureDefinition& Def, const UDMXEntityFixturePatch* Patch)
	{
		if (Def.DefinitionId.IsNone() || Ids.Contains(Def.DefinitionId)) Errors.Add(TEXT("Duplicate or empty definition"));
		Ids.Add(Def.DefinitionId);
		if (Def.SupplementSource.IsEmpty() && !Sources.Remove(FName(*Def.GDTFSource.ToSoftObjectPath().GetLongPackageName()))) Errors.Add(TEXT("Duplicate or unregistered source"));
		if (!Def.FixtureTypeId.IsValid() || Types.Contains(Def.FixtureTypeId)) Errors.Add(TEXT("Duplicate or invalid type"));
		Types.Add(Def.FixtureTypeId);
		if (!Patch || !Patch->GetFixtureType() || !Patch->GetActiveMode() || Patch->GetID() != Def.FixturePatchId ||
			Patch->GetFixtureType()->GetID() != Def.FixtureTypeId || Patch->GetUniverseID() != Def.Universe ||
			Patch->GetStartingChannel() != Def.Address || Patch->GetChannelSpan() != Def.ChannelSpan)
			Errors.Add(TEXT("Missing or mismatched patch"));
		// A sparse mode may use a channel beyond the size of UE's patch
		// cache. Include that last channel in range and collision checks.
		int32 Footprint = Def.ChannelSpan;
		if (Patch && Patch->GetActiveMode())
		{
			Footprint = FMath::Max(Footprint, Patch->GetActiveMode()->ChannelSpan);
			for (const auto& Function : Patch->GetActiveMode()->Functions)
				Footprint = FMath::Max(Footprint, Function.GetLastChannel());
			if (Footprint > Def.ChannelSpan) Errors.Add(FString::Printf(TEXT("Mode needs %d channels"), Footprint));
		}
		if (Def.Universe < 1 || Def.Universe > 63999 || Def.Address < 1 || Def.Address > 512 ||
			Footprint < 1 || Footprint > 513 - Def.Address)
		{
			Errors.Add(TEXT("Address out of range"));
			return;
		}
		for (int32 Channel = Def.Address; Channel < Def.Address + Footprint; ++Channel)
		{
			const int32 AddressKey = Def.Universe * 512 + Channel;
			if (Occupied.Contains(AddressKey)) Errors.AddUnique(TEXT("Overlapping footprint"));
			Occupied.Add(AddressKey);
		}
	}

	void CheckBehavior(ATSAVDMXFixture* Fixture)
	{
		auto* Beam = Fixture->GetBeamLightComponent();
		if (!Beam) { Errors.Add(TEXT("No beam")); return; }
		Fixture->ApplyNormalizedDMX(.5f, .5f, 0, FLinearColor::White, 0);
		if (Beam->Intensity != 0 || Fixture->LastDimmerValue != 0) Errors.Add(TEXT("Blackout"));
		const float Wide = Beam->OuterConeAngle;
		const FVector Initial = Beam->GetForwardVector();
		// Exercise the programmer path as well as direct normalized control. Limit
		// each test movement to 40 degrees to avoid full-turn false negatives.
		const float Pan = Fixture->PanMaxDegrees - Fixture->PanMinDegrees;
		const float Tilt = Fixture->TiltMaxDegrees - Fixture->TiltMinDegrees;
		const auto Probe = [](float Span) { return .5f + FMath::Min(.35f, 40.f / FMath::Max(1.f, FMath::Abs(Span))); };
		FDMXNormalizedAttributeValueMap Values;
		Values.Map.Add(FDMXAttributeName(TEXT("Tilt")), Probe(Tilt));
		Fixture->ApplyAttributeValues(Values, true);
		const FVector Tilted = Beam->GetForwardVector();
		if (FMath::Abs(Tilt) > .1f && Initial.Equals(Tilted, 1.e-5)) Errors.Add(TEXT("Tilt does not steer"));
		Values.Map.Reset();
		Values.Map.Add(FDMXAttributeName(TEXT("Pan")), Probe(Pan));
		Values.Map.Add(FDMXAttributeName(TEXT("Dimmer")), .5f);
		Values.Map.Add(FDMXAttributeName(TEXT("Zoom")), 1.f);
		Values.Map.Add(FDMXAttributeName(TEXT("Red")), .2f);
		Values.Map.Add(FDMXAttributeName(TEXT("Green")), .4f);
		Values.Map.Add(FDMXAttributeName(TEXT("Blue")), .8f);
		Fixture->ApplyAttributeValues(Values, true);
		const FVector Direction = Beam->GetForwardVector();
		const FVector PanAxis = (Fixture->ModelRotation.Quaternion() * Fixture->PanPivotRotation.Quaternion()).GetUpVector();
		if (FMath::Abs(Pan) > .1f && FMath::Abs(PanAxis.Dot(Tilted)) < .9999 && Tilted.Equals(Direction, 1.e-5))
			Errors.Add(TEXT("Pan does not steer"));
		if (Direction.ContainsNaN() || !Direction.IsNormalized() ||
			!FMath::IsNearlyEqual(Fixture->CurrentPanDegrees, Fixture->PanMinDegrees + Pan * Probe(Pan), .01f) ||
			!FMath::IsNearlyEqual(Fixture->CurrentTiltDegrees, Fixture->TiltMinDegrees + Tilt * Probe(Tilt), .01f))
			Errors.Add(TEXT("Pan or tilt response"));
		const float Narrow = FMath::Clamp(Fixture->MinimumBeamAngleDegrees, 1.f, 89.f);
		if (!FMath::IsNearlyEqual(Wide, FMath::Clamp(Fixture->MaximumBeamAngleDegrees, Narrow, 89.f), .01f) ||
			!FMath::IsNearlyEqual(Beam->OuterConeAngle, Narrow, .01f)) Errors.Add(TEXT("Zoom"));
		if (Fixture->MaximumIntensityLumens <= 0 || !FMath::IsNearlyEqual(Beam->Intensity, .5f * Fixture->MaximumIntensityLumens, .1f)
			|| Beam->IsVisible()!=Fixture->ProjectsBeam() || Beam->AttenuationRadius <= 0 || Fixture->LastDimmerValue != .5f) Errors.Add(TEXT("Dimmer"));
		if (!Beam->GetLightColor().Equals(FLinearColor(.2f, .4f, .8f), .02f)) Errors.Add(TEXT("RGB"));

		// Test the same payload used by .tsav, including the active patch mode.
		auto* Copy = World->SpawnActor<ATSAVDMXFixture>();
		if (!Copy || !Copy->RestoreTSAVState(Fixture->CaptureTSAVState()))
			Errors.Add(TEXT("Fixture state failed to load"));
		else if (!Copy->GetFixturePatch() ||
			!Fixture->GetFixturePatch() || Copy->GetFixturePatch()->GetStartingChannel() != Fixture->GetFixturePatch()->GetStartingChannel() ||
			Copy->GetFixturePatch()->GetUniverseID() != Fixture->GetFixturePatch()->GetUniverseID() ||
			Copy->GetFixturePatch()->GetChannelSpan() != Fixture->GetFixturePatch()->GetChannelSpan())
			Errors.Add(TEXT("Restored patch changed"));
		else if (Copy->GetComponentsBoundingBox(true).GetSize().Equals(Fixture->GetComponentsBoundingBox(true).GetSize(),.1)==false &&
			Fixture->FixtureDefinitionId.ToString().StartsWith(TEXT("SX_"))) Errors.Add(TEXT("Restored import bounds changed"));
		else if (Copy->FixtureDefinitionId != Fixture->FixtureDefinitionId || Copy->GetRepeatedLensCount() != Fixture->GetRepeatedLensCount())
			Errors.Add(TEXT("Restored model changed"));
		else if (!Copy->GetBeamLightComponent()->GetForwardVector().Equals(Direction, .001) ||
			!Copy->GetBeamLightComponent()->GetLightColor().Equals(Beam->GetLightColor(), .02f) ||
			!FMath::IsNearlyEqual(Copy->GetBeamLightComponent()->Intensity, Beam->Intensity, .1f))
			Errors.Add(TEXT("Restored output changed"));
		if (Copy) Copy->Destroy();
	}

	void RecordPart(const USceneComponent* Part, const FString& Name, const FBox& Bounds)
	{
		const FVector Origin = Current->GetActorLocation();
		const FVector Pivot = Part->GetComponentLocation() - Origin;
		const FVector Center = Bounds.GetCenter() - Origin;
		const FVector Extent = Bounds.GetSize();
		const FVector Scale = Part->GetComponentScale();
		PartCSV += FString::Printf(TEXT("%d,%s,%s,%s,%.5f,%.5f,%.5f,%.3f,%.3f,%.3f,%.3f,%.3f,%.3f,%.3f,%.3f,%.3f\r\n"),
			Index + 1, *Quote(Current->FixtureDefinitionId.ToString()), *Quote(Part->GetName()), *Quote(Name),
			Scale.X, Scale.Y, Scale.Z, Pivot.X, Pivot.Y, Pivot.Z, Center.X, Center.Y, Center.Z, Extent.X, Extent.Y, Extent.Z);
	}

	void Inspect(const FTSAVDMXFixtureDefinition& Def)
	{
		Errors.Reset();
		Notes.Reset();
		NumParts = Retry = Warmup = 0;
		Size = FVector::ZeroVector;
		auto* Fixture = World->SpawnActor<ATSAVDMXFixture>(FVector(0, 0, 5000), FRotator::ZeroRotator);
		Current = Fixture;
		if (!Fixture) { Errors.Add(TEXT("Spawn")); return; }
		if (!Fixture->ApplyFixtureDefinition(Def)) Errors.Add(TEXT("Definition or source missing"));
		Fixture->DMXComponent->SetReceiveDMXFromPatch(false);
		Fixture->SetActorTickEnabled(false);
		CheckPatch(Def, Fixture->GetFixturePatch());
		CheckBehavior(Fixture);
		Fixture->ApplyNormalizedDMX(.5f, .5f, 0, FLinearColor::White, 0);
		for (const auto* Ref : {&Def.BaseMesh, &Def.YokeMesh, &Def.HeadMesh, &Def.LensMesh})
		{
			if (!Ref->IsNull() && !Ref->LoadSynchronous()) Errors.AddUnique(TEXT("Unresolved model part"));
		}
		FBox Box(ForceInit), Housing(ForceInit);
		TArray<FBox, TInlineAllocator<4>> Parts;
		TInlineComponentArray<UStaticMeshComponent*> Components(Fixture);
		for (const auto* Part : Components)
		{
			const UStaticMesh* Mesh = Part->GetStaticMesh();
			if (!Mesh || !Part->IsVisible() || Part->bHiddenInGame) continue;
			const FBox Bounds = Part->CalcBounds(Part->GetComponentTransform()).GetBox();
			if (!Bounds.IsValid || Bounds.GetCenter().ContainsNaN() || Bounds.GetSize().ContainsNaN() || Bounds.GetSize().GetMax() < .001 ||
				(bSheets && Mesh->GetNumVertices(0) < 3))
			{
				Errors.Add(TEXT("Invalid geometry on ") + Part->GetName());
				continue;
			}
			++NumParts;
			RecordPart(Part, Mesh->GetName(), Bounds);
			Box += Bounds;
			Parts.Add(Bounds);
			if (Part->GetFName() != TEXT("Lens Mesh")) Housing += Bounds;
			for (int32 Slot = 0; Slot < Part->GetNumMaterials(); ++Slot)
			{
				if (!Part->GetMaterial(Slot) || Part->GetMaterial(Slot) == UMaterial::GetDefaultMaterial(MD_Surface))
					Notes.AddUnique(TEXT("Check surface material"));
			}
		}
		if (!Def.SupplementSource.IsEmpty())
		{
			TInlineComponentArray<UProceduralMeshComponent*> Imported(Fixture);
			for(const auto* Part:Imported)
			{
				if(!Part->ComponentHasTag(TEXT("ShowFixture")))continue;
				const FBox Bounds=Part->CalcBounds(Part->GetComponentTransform()).GetBox();
				if(!Part->IsVisible() || !Part->GetNumSections() || !Bounds.IsValid ||
					Bounds.GetSize().ContainsNaN() || Bounds.GetSize().GetMax()<.001 || !Part->GetMaterial(0))
				{Errors.Add(TEXT("Invalid imported part"));continue;}
				++NumParts; Box+=Bounds;Parts.Add(Bounds);
				if(!Part->ComponentHasTag(TEXT("lens")))Housing+=Bounds;
				RecordPart(Part,Part->ComponentTags.Last().ToString(),Bounds);
				const FString Parent=Part->GetAttachParent()?Part->GetAttachParent()->GetName():FString();
				if(Parent.IsEmpty() ||
					(Part->ComponentHasTag(TEXT("yoke")) && Parent!=TEXT("Pan Pivot")) ||
					((Part->ComponentHasTag(TEXT("head"))||Part->ComponentHasTag(TEXT("lens"))) && Parent!=TEXT("Tilt Pivot")))
					Errors.Add(TEXT("Incorrect motion parent"));
			}
			if(!NumParts)Errors.Add(TEXT("Missing imported geometry"));
			if(Def.bReviewPatch)Notes.Add(TEXT("Check DMX mode and footprint"));
		}
		if (!Box.IsValid) { Errors.Add(TEXT("No visible housing or lens")); return; }
		if (Fixture->GetRepeatedLensCount() > 0)
		{
			++RepeatedFixtures;
			RepeatedLenses += Fixture->GetRepeatedLensCount();
			const auto* Faces = Fixture->FindComponentByClass<UProceduralMeshComponent>();
			const FBox LensBounds = Faces ? Faces->CalcBounds(Faces->GetComponentTransform()).GetBox() : FBox(ForceInit);
			if (!Faces || !Faces->IsVisible() || Faces->bHiddenInGame || !Faces->GetNumSections() ||
				!LensBounds.IsValid || LensBounds.GetSize().ContainsNaN() || LensBounds.GetSize().GetMax() < .001)
			{
				Errors.Add(TEXT("Invalid repeated lenses"));
			}
			else
			{
				RecordPart(Faces, TEXT("Procedural"), LensBounds);
				Box += LensBounds;
				Parts.Add(LensBounds);
				++NumParts;
			}
		}
		TotalParts += NumParts;
		Size = Box.GetSize();
		if (Size.GetMax() < 2 || Size.GetMax() > 500) Notes.Add(TEXT("Check overall size"));
		if (Housing.IsValid && Fixture->GetBeamLightComponent() && Housing.ComputeSquaredDistanceToPoint(Fixture->GetBeamLightComponent()->GetComponentLocation()) >
			FMath::Square(FMath::Max(5., Size.GetMax() * .25))) Notes.Add(TEXT("Check lens alignment"));
		// Trace from one part to the rest. Merely checking for a neighbor
		// would miss a head and lens floating together above the base and yoke.
		TArray<int32, TInlineAllocator<4>> Connected;
		Connected.Add(0);
		for (int32 I = 0; I < Connected.Num(); ++I)
		{
			const FBox Expanded = Parts[Connected[I]].ExpandBy(FMath::Max(5., Size.GetMax() * .10));
			for (int32 J = 0; J < Parts.Num(); ++J)
			{
				if (Expanded.Intersect(Parts[J])) Connected.AddUnique(J);
			}
		}
		if (Connected.Num() != Parts.Num()) Notes.Add(TEXT("Check part spacing"));
		if (bSheets)
		{
			Camera->ShowOnlyActors = {Fixture, Camera->GetOwner()};
			// Look obliquely into the actual aperture, including -Z arrays. Keep
			// the lens lit without washing out the body with a nearby spotlight.
			Fixture->ApplyNormalizedDMX(.5f, .5f, .15f, FLinearColor(.26f, .66f, 1), 0);
			auto* Beam = Fixture->GetBeamLightComponent();
			if (Beam) Beam->SetVisibility(false);
			const FVector Axis = Beam ? Beam->GetForwardVector() : -FVector::UpVector;
			FVector Tangent = FVector::VectorPlaneProject(FVector(1, -1.6, .65), Axis).GetSafeNormal();
			if (Tangent.IsNearlyZero()) Tangent = Axis.Cross(FVector::UpVector).GetSafeNormal();
			const FVector View = (.8 * Axis + Tangent).GetSafeNormal();
			const double Distance = FMath::Max(4., Size.Size() * 2.05);
			Camera->SetWorldLocationAndRotation(Box.GetCenter() + View * Distance, (-View).Rotation());
			Backdrop->SetRelativeLocation(FVector(1.5 * Distance, 0, 0));
			Backdrop->SetRelativeScale3D(FVector(.01, Distance * .012, Distance * .012));
			Fill->SetRelativeLocation(FVector(0, .25 * Distance, -.1 * Distance));
			Fill->SetAttenuationRadius(static_cast<float>(Distance * 4));
			KeyLight->SetRelativeLocation(FVector(.4 * Distance, -.7 * Distance, .65 * Distance));
			KeyLight->SetAttenuationRadius(static_cast<float>(Distance * 4));
		}
	}

	bool AwaitGeometry() const
	{
		if (Backdrop->IsPSOPrecaching() || !Backdrop->IsRenderStateCreated()) return true;
		TInlineComponentArray<UPrimitiveComponent*> Pieces(Current.Get());
		for (const auto* Piece : Pieces)
		{
			if (!Piece->IsVisible() || Piece->bHiddenInGame) continue;
			const auto* Part = Cast<UStaticMeshComponent>(Piece);
			if (Part && !Part->GetStaticMesh()) continue;
			if ((Part || Piece->IsA<UProceduralMeshComponent>()) && !Piece->IsRenderStateCreated()) return true;
			if (Piece->IsPSOPrecaching()) return true;
		}
		return false;
	}

	bool CaptureTile()
	{
		Camera->CaptureScene();
		FImage Image;
		if (!FImageUtils::GetRenderTargetImage(Camera->TextureTarget, Image) || Image.Format != ERawImageFormat::BGRA8 ||
			Image.SizeX != Tile || Image.SizeY != Tile) return false;
		const auto Pixels = Image.AsBGRA8();
		// The first cold captures can contain silhouettes on a black target
		// before the unlit panel and emissive lens shader are ready. The
		// subject fits inside a circle, leaving all four corners uncovered.
		for (int32 Y : {4, Tile - 5})
		{
			for (int32 X : {4, Tile - 5})
			{
				const FColor Corner = Pixels[Y * Tile + X];
				if (Corner.R < 40 || Corner.G <= Corner.R || Corner.B <= Corner.G) return false;
			}
		}
		// A smooth gradient from the camera vignette is present even when
		// the subject is invisible. Require silhouette or surface edges.
		const auto Delta = [](const FColor& A, const FColor& B)
		{
			return FMath::Abs(A.R - B.R) + FMath::Abs(A.G - B.G) + FMath::Abs(A.B - B.B);
		};
		int32 Edges = 0, HousingPixels = 0;
		for (int32 Y = 0; Y < Tile; ++Y)
		{
			const int32 Offset = ((Index % PerPage / Side) * Tile + Y) * Width + (Index % Side) * Tile;
			for (int32 X = 0; X < Tile; ++X)
			{
				const FColor P = Pixels[Y * Tile + X];
				// Dark cases and neutral trim differ from both the slate panel
				// and the cyan aperture. A lens alone can pass the edge check.
				if (P.R < 90 || (P.R > 130 && P.B < P.R + 12)) ++HousingPixels;
				if ((X >= 2 && Delta(P, Pixels[Y * Tile + X - 2]) > 24) ||
					(Y >= 2 && Delta(P, Pixels[(Y - 2) * Tile + X]) > 24)) ++Edges;
				Sheet[Offset + X] = (X == 0 || Y == 0) ? FColor(44, 53, 64) : FColor(P.R, P.G, P.B);
			}
		}
		// A few real profiles consist solely of a luminous diffuser. Give
		// their shells extra time to stream before accepting that result.
		return Edges >= 16 && (HousingPixels >= 16 || Retry >= 24);
	}

	// This index stays next to the sheets. It works offline without a web server
	// or a second copy of the images. Never interpolate profile text into script.
	void AddCard(const FTSAVDMXFixtureDefinition& Def, bool bSafe, bool bEncodes)
	{
		const FString Page = FString::Printf(TEXT("Fixtures-%02d.png"), Index / PerPage + 1);
		const auto* Patch=Current.IsValid()?Current->GetFixturePatch():nullptr;
		const auto* Mode=Patch?Patch->GetActiveMode():nullptr;
		const FString PatchText=Patch ? FString::Printf(TEXT("U%d.%03d-%03d &middot; Patch %d ch &middot; Active mode %d ch"),
			Patch->GetUniverseID(),Patch->GetStartingChannel(),Patch->GetStartingChannel()+Patch->GetChannelSpan()-1,
			Patch->GetChannelSpan(),Mode ? Mode->ChannelSpan : 0) : TEXT("Unpatched");
		Cards += FString::Printf(
			TEXT("<article class='%s %s %s %s %s'><a class='plate' href='%s' target='_blank' rel='noopener' aria-label='Open sheet for model %d'>")
			TEXT("<span>#%03d</span><i style='width:%dpx;height:%dpx;background-image:url(%s);background-position:-%dpx -%dpx'></i></a>")
			TEXT("<div><small>%s</small><h2>%s</h2><p>%s &middot; Catalog %d ch</p><p>%s</p>")
			TEXT("<p>%.1f &times; %.1f &times; %.1f cm</p>%s<strong>%s</strong><em>%s</em><details><summary>Source ID</summary>%s</details></div></article>\n"),
			Errors.IsEmpty() ? TEXT("pass") : TEXT("fail"), Def.bUsesPrimitiveFallback ? TEXT("primitive") : TEXT(""),
			bSafe ? TEXT("generic") : TEXT(""), Notes.ContainsByPredicate([](const FString& Note) { return Note.StartsWith(TEXT("Check ")); }) ? TEXT("review") : TEXT(""), bEncodes ? TEXT("output") : (Def.IsLightOption()?TEXT("offline"):TEXT("")), *Page, Index + 1, Index + 1, Tile, Tile,
			*Page, (Index % Side) * Tile, (Index % PerPage / Side) * Tile, *EscapeHTML(Def.Manufacturer.ToString()),
			*EscapeHTML(Def.DisplayName.ToString()), *EscapeHTML(Def.GDTFModeName), Def.ChannelSpan, *PatchText,
			Size.X, Size.Y, Size.Z, Current.IsValid() && Current->GetRepeatedLensCount() ?
			*FString::Printf(TEXT("<p>%d lens faces</p>"), Current->GetRepeatedLensCount()) : TEXT(""),
			Errors.IsEmpty() ? TEXT("Checks passed") : *EscapeHTML(FString::Join(Errors, TEXT(" / "))),
			*EscapeHTML(FString::Join(Notes, TEXT(" / "))), *EscapeHTML(Def.DefinitionId.ToString()));
	}

	bool SaveIndex() const
	{
		const FString Header = TEXT(R"HTML(<!doctype html>
<html lang="en"><head><meta charset="utf-8"><meta name="viewport" content="width=device-width,initial-scale=1">
<title>Event Production Planner | Fixture review</title>
<style>
*{box-sizing:border-box}body{margin:0;background:#10161d;color:#edf3fa;font:15px/1.45 "Segoe UI",sans-serif}
header,nav,main{padding:16px 4vw}header{padding-top:36px}h1{font-size:32px;margin:2px 0 8px}header p{max-width:860px}
small{color:#9cb0c7;font-size:12px;letter-spacing:.06em;text-transform:uppercase}a{color:#7cdbec}
nav{display:flex;gap:12px;flex-wrap:wrap;align-items:center;position:sticky;top:0;background:#10161df7;z-index:1}
input,select{font:inherit;color:inherit;background:#202c39;border:1px solid #52677c;padding:9px 12px;border-radius:6px;min-width:0}
input{flex:1}main{display:grid;grid-template-columns:repeat(auto-fill,minmax(min(242px,100%),1fr));gap:14px}
article{background:#1d2835;border-radius:8px;overflow:hidden;overflow-wrap:anywhere}
.plate{background:#080c11;display:grid;place-items:center;position:relative}.plate span{position:absolute;top:7px;left:10px;color:#c3d5e4}
article div{padding:14px}h2{font-size:17px;margin:3px 0 8px}p{margin:3px 0;color:#bfccdc}strong,em{display:block;font-style:normal}
strong{margin-top:10px;color:#71e3bd}.fail strong{color:#ff9687}em{color:#f2c482}details{margin-top:10px;color:#9fb4c8;font-size:13px}summary{cursor:pointer}
</style></head><body>
<header><small>Event Production Planner</small><h1>Fixture review</h1>
<p>Each model is centered and viewed from the lens side at 15% dimmer. Sizes are the visible bounds along X, Y and Z. Select an image to open the full sheet.</p>
<p>Checks cover the loaded model, patch, virtual controls and saved state. Primitive parts and generic modes are approximations. Compare the model and channel layout with the physical fixture before a show.</p></header>
<nav><input type="search" id="search" aria-label="Find a fixture" placeholder="Search make, model, ID or mode">
<select id="filter" aria-label="Filter results"><option value="">All fixtures</option><option value="fail">Failed checks</option>
<option value="primitive">Primitive parts</option><option value="generic">Generic mode</option><option value="review">Model warnings</option><option value="output">Art-Net encode passed</option><option value="offline">Preview lights only</option></select>
<output id="count"></output><a href="Fixtures.csv">Fixtures CSV</a><a href="Parts.csv">Parts CSV</a></nav><main>
)HTML");
		const FString Footer = TEXT(R"HTML(</main>
<script>
const search=document.querySelector('#search'),filter=document.querySelector('#filter'),count=document.querySelector('#count');
const cards=Array.from(document.querySelectorAll('article'),el=>[el,el.textContent.toLowerCase()]);
function update(){let n=0;const words=search.value.toLowerCase().trim().split(/\s+/);
for(const [el,text] of cards){el.hidden=!(words.every(w=>text.includes(w))&&(!filter.value||el.classList.contains(filter.value)));if(!el.hidden)n++}
count.textContent=n+' of '+cards.length}search.oninput=filter.onchange=update;update();
</script></body></html>)HTML");
		return FFileHelper::SaveStringToFile(Header + Cards + Footer, *(Directory / TEXT("Fixtures.html")), FFileHelper::EEncodingOptions::ForceUTF8);
	}

	void Record(const FTSAVDMXFixtureDefinition& Def)
	{
		const bool bSafe = Def.GDTFModeName == TEXT("TSAV Safe 9 Channel");
		if (Def.bUsesPrimitiveFallback) { ++Fallbacks; Notes.Add(TEXT("Primitive parts")); }
		if (Def.bUsesEmbeddedModel) ++Embedded;
		if (Def.bUsesInvalidProfileFallback) { ++Invalid; Notes.Add(TEXT("Invalid source profile")); }
		if (bSafe) { ++SafeModes; Notes.Add(TEXT("Generic mode")); }
		if (Def.ShowKind==TEXT("Other")) Notes.Add(Def.bReviewPatch ? TEXT("Accessory / no patch assigned on placement") : TEXT("Accessory / no light output"));
		else if (Def.ShowKind==TEXT("Pixels")) Notes.Add(TEXT("Emissive surface"));
		else if (!Def.IsLightOption()) Notes.Add(TEXT("Excluded from light picker"));
		bool bEncodes=false;
		const auto* Patch=Current.IsValid()?Current->GetFixturePatch():nullptr;
		const auto* Mode=Patch?Patch->GetActiveMode():nullptr;
		FString Reason;
		if(Def.IsLightOption() && Current.IsValid())
		{
			Reason=TSAVArtChannels::PreviewReason(Def,*Current.Get());
			bEncodes=Reason.IsEmpty();
			if(bEncodes) { ++DMXReady; Notes.Add(TEXT("Art-Net encode passed")); }
			else { ++DMXSkipped; Notes.Add(TEXT("Preview only - ")+Reason); }
		}
		if (bSheets) AddCard(Def, bSafe,bEncodes);
		if (Errors.Num())
		{
			++Failures;
			UE_LOG(LogTSAVPrevisRuntime, Error, TEXT("Fixture %d %s: %s"), Index + 1, *Def.DefinitionId.ToString(), *FString::Join(Errors, TEXT(" | ")));
		}
		CSV += FString::Printf(TEXT("%d,%s,%s,%s,%s,%d,%d,%d,%d,%d,%d,%d,%d,%d,%.2f,%.2f,%.2f,%.2f,%.2f,%d,%d,%d,%s,%s"),
			Index + 1, *Quote(Def.DefinitionId.ToString()), *Quote(Def.Manufacturer.ToString()), *Quote(Def.DisplayName.ToString()),
			*Quote(Def.GDTFModeName), Def.Universe, Def.Address, Def.ChannelSpan, Def.bUsesEmbeddedModel, Def.bUsesPrimitiveFallback,
			bSafe, Def.bUsesInvalidProfileFallback, NumParts, Current.IsValid() ? Current->GetRepeatedLensCount() : 0, Size.X, Size.Y, Size.Z,
			Current.IsValid() ? Current->PanMaxDegrees - Current->PanMinDegrees : 0.f,
			Current.IsValid() ? Current->TiltMaxDegrees - Current->TiltMinDegrees : 0.f,
			bSheets ? Index / PerPage + 1 : 0, bSheets ? Index % PerPage / Side + 1 : 0, bSheets ? Index % Side + 1 : 0,
			*Quote(FString::Join(Errors, TEXT(" | "))), *Quote(FString::Join(Notes, TEXT(" | "))));
		CSV += FString::Printf(TEXT(",%d,%d,%d,%d,%d,%s\r\n"),
			Patch?Patch->GetUniverseID():0,Patch?Patch->GetStartingChannel():0,
			Patch?Patch->GetStartingChannel()+Patch->GetChannelSpan()-1:0,Patch?Patch->GetChannelSpan():0,
			Mode?Mode->ChannelSpan:0,*Quote(Reason));
		if (Current.IsValid()) Current->Destroy();
		Current.Reset();
		++Index;
		if (Index % PerPage != 0 && Index != Catalog->Fixtures.Num()) return;
		if (bSheets)
		{
			TArray64<uint8> PNG;
			FImageUtils::PNGCompressImageArray(Width, Width, Sheet, PNG);
			const FString Path = Directory / FString::Printf(TEXT("Fixtures-%02d.png"), (Index - 1) / PerPage + 1);
			if (PNG.IsEmpty() || !FFileHelper::SaveArrayToFile(PNG, *Path)) bOutputOK = false;
		}
		if (!FFileHelper::SaveStringToFile(CSV, *(Directory / TEXT("Fixtures.csv")), FFileHelper::EEncodingOptions::ForceUTF8)) bOutputOK = false;
		if (!FFileHelper::SaveStringToFile(PartCSV, *(Directory / TEXT("Parts.csv")), FFileHelper::EEncodingOptions::ForceUTF8)) bOutputOK = false;
		UE_LOG(LogTSAVPrevisRuntime, Display, TEXT("Fixtures checked %d/%d, failed=%d"), Index, Catalog->Fixtures.Num(), Failures);
	}

	bool Tick()
	{
		if (!Catalog.IsValid())
		{
			if (!GEngine) return true;
			for (const auto& Context : GEngine->GetWorldContexts())
			{
				UWorld* GameWorld = Context.World();
				if (GameWorld && GameWorld->IsGameWorld() && GameWorld->HasBegunPlay())
					return Start(GameWorld) ? true : Finish(false);
			}
			return true;
		}
		if (!World.IsValid()) return Finish(false);
		if (Current.IsValid())
		{
			// On a cold GPU cache the lens can appear a few frames before
			// the housing. Wait for every material before assessing the tile.
			if (++Warmup <= 180 && (Warmup <= (Index == 0 ? 40 : 2) || AwaitGeometry())) return true;
			if (!CaptureTile())
			{
				if (++Retry < 90) return true;
				Errors.Add(TEXT("Empty capture, incomplete backdrop or readback failed"));
			}
			Record(Catalog->Fixtures[Index]);
		}
		// Defer a capture by one frame for scene proxy creation and material streaming.
		for (int32 Batch = 0; Batch < 12 && Index < Catalog->Fixtures.Num(); ++Batch)
		{
			if (bSheets && Index % PerPage == 0) Sheet.Init(FColor(16, 20, 24), Width * Width);
			Inspect(Catalog->Fixtures[Index]);
			if (bSheets && Current.IsValid() && NumParts) return true;
			Record(Catalog->Fixtures[Index]);
		}
		if (Index < Catalog->Fixtures.Num()) return true;
		if (bSheets && !SaveIndex()) bOutputOK = false;
		UE_LOG(LogTSAVPrevisRuntime,Display,TEXT("TSAV_OUTPUT_REVIEW encoded=%d previewOnly=%d"),DMXReady,DMXSkipped);
		int32 Options=0;
		for(const auto& Item:Catalog->Fixtures)if(Item.IsLightOption())++Options;
		if(DMXReady<1 || DMXReady+DMXSkipped!=Options)bOutputOK=false;
		for (const FName& Source : Sources)
			UE_LOG(LogTSAVPrevisRuntime, Error, TEXT("Missing fixture definition for %s"), *Source.ToString());
		if (!RepeatedFixtures)
			UE_LOG(LogTSAVPrevisRuntime, Error, TEXT("No repeated lens layouts found. Verify that FixtureLayouts/Emitters.json was staged."));
		return Finish(Sources.IsEmpty() && Ids.Num() == Index && Index >= 1771 && RepeatedFixtures > 0 && !Failures && bOutputOK);
	}

	bool Finish(bool bOK)
	{
		UE_LOG(LogTSAVPrevisRuntime, Display, TEXT("%s count=%d failed=%d visibleParts=%d embedded=%d primitive=%d safeModes=%d invalidSources=%d repeatedFixtures=%d repeatedLenses=%d sheets=%d output=%s"),
			bOK ? TEXT("TSAV_FIXTURE_AUDIT_PASS") : TEXT("TSAV_FIXTURE_AUDIT_FAIL"), Index, Failures, TotalParts, Embedded,
			Fallbacks, SafeModes, Invalid, RepeatedFixtures, RepeatedLenses, bSheets, *Directory);
		FPlatformMisc::RequestExit(false);
		return false;
	}
};

static FAutoConsoleCommand ReviewCommand(
	TEXT("tsav.ValidateFixturesAndQuit"),
	TEXT("Test the cooked fixture catalog in an unattended game. Add -TSAVFixtureSheets for GPU contact sheets."),
	FConsoleCommandDelegate::CreateLambda([]()
	{
		if (GIsEditor || !FApp::IsUnattended()) return;
		FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda(
			[Review = MakeShared<FReview>()](float) { return Review->Tick(); }));
	}));
}
#endif
