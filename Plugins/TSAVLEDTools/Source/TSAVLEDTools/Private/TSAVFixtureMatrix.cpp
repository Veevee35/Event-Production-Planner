// Copyright TSAV. All Rights Reserved.
#include "TSAVDMXFixture.h"
#include "Components/SceneComponent.h"
#include "Components/SpotLightComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Dom/JsonObject.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Materials/MaterialInterface.h"
#include "Engine/StaticMesh.h"
#include "ProceduralMeshComponent.h"
#include "Serialization/JsonSerializer.h"
#include "Library/DMXEntityFixturePatch.h"
#include "Library/DMXEntityFixtureType.h"
#include "Misc/DefaultValueHelper.h"

const FJsonObject* ATSAVDMXFixture::FindCatalogLayout() const
{
	if (FixtureDefinitionId.IsNone()) return nullptr;
	static const TSharedPtr<FJsonObject> Layouts = []()
	{
		TSharedPtr<FJsonObject> Parsed;
		FString Json;
		const FString Path = FPaths::ProjectPluginsDir() / TEXT("TSAVLEDTools/Content/FixtureLayouts/Emitters.json");
		if (!FFileHelper::LoadFileToString(Json, *Path) ||
			!FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Json), Parsed))
		{
			UE_LOG(LogTemp, Warning, TEXT("TSAV emitter layouts unavailable at %s. Using catalog meshes."), *Path);
			Parsed.Reset();
		}
		return Parsed;
	}();
	const TSharedPtr<FJsonObject>* Layout = nullptr;
	FString Mode;
	if (!Layouts || !Layouts->TryGetObjectField(FixtureDefinitionId.ToString(), Layout) ||
		!(*Layout)->TryGetStringField(TEXT("mode"), Mode) || !Mode.Equals(GDTFModeName, ESearchCase::IgnoreCase)) return nullptr;
	return Layout->Get();
}

namespace TSAVApertures
{
	// Keep arrays of rectangular or round optics on a continuous dark plate
	// even when the original file only supplied a circular substitute body.
	static void AddPlate(UProceduralMeshComponent* Mesh, UMaterialInterface* Surface,
		const TArray<FVector>& Faces, double Depth)
	{
		if (!Surface || Faces.Num()<3) return;
		const FBox Bounds(Faces);
		TArray<FVector2D> Points;
		Points.Reserve(Faces.Num());
		for (const auto& P : Faces) Points.Emplace(P.X,P.Y);
		Points.Sort([](const FVector2D& A, const FVector2D& B) { return A.X==B.X ? A.Y<B.Y : A.X<B.X; });
		TArray<FVector2D> Hull;
		auto Extend = [&Hull](const FVector2D& P,int32 Start)
		{
			while (Hull.Num()>=Start+2 && FVector2D::CrossProduct(Hull.Last()-Hull.Last(1),P-Hull.Last())<=.000001)
				Hull.Pop(EAllowShrinking::No);
			Hull.Add(P);
		};
		for (const auto& P : Points) Extend(P,0);
		const int32 Turn=Hull.Num()-1;
		for (int32 I=Points.Num()-2; I>=0; --I) Extend(Points[I],Turn);
		Hull.Pop(EAllowShrinking::No);
		if (Hull.Num()<3) return;
		TArray<FVector> Vertices, Normals;
		TArray<int32> Indices;
		const double Z=Bounds.Max.Z+.06;
		const FVector2D Center(Bounds.GetCenter());
		const FVector Rise(0,0,Depth);
		auto Corner=[&](int32 I)
		{
			const FVector2D& P=Hull[I];
			return FVector(P+(P-Center).GetSafeNormal()*.34,Z);
		};
		auto Triangle=[&](FVector A,FVector B,FVector C)
		{
			const FVector N=FVector::CrossProduct(C-A,B-A).GetSafeNormal();
			for (FVector P : {A,B,C}) { Indices.Add(Vertices.Add(P)); Normals.Add(N); }
		};
		for (int32 I=0;I<Hull.Num();++I)
		{
			const FVector A=Corner(I), B=Corner((I+1)%Hull.Num());
			if (I>0 && I+1<Hull.Num())
			{
				Triangle(Corner(0),A,B);
				Triangle(Corner(0)+Rise,B+Rise,A+Rise);
			}
			Triangle(A,A+Rise,B+Rise);
			Triangle(A,B+Rise,B);
		}
		Mesh->CreateMeshSection_LinearColor(1,Vertices,Indices,Normals,
			TArray<FVector2D>(), TArray<FLinearColor>(), TArray<FProcMeshTangent>(), false);
		Mesh->SetMaterial(1,Surface);
	}
}

// Cooked fixtures only keep the first mesh for each articulated role. Restore
// the individual apertures without creating hundreds of dynamic light proxies.
// The single preview beam is centered over the array. Real matrix patches
// continue to use their per-cell lights below.
void ATSAVDMXFixture::BuildEmitterFaces()
{
	if (EmitterFaces->GetNumSections()) EmitterFaces->ClearAllMeshSections();
	RepeatedLensCount = 0;
	if (FixtureDefinitionId.IsNone() || !LensMaterial || (!HeadMesh && !BaseMesh && !YokeMesh)) return;
	const auto* Layout = FindCatalogLayout();
	const TArray<TSharedPtr<FJsonValue>>* Lenses = nullptr;
	if (!Layout || !Layout->TryGetArrayField(TEXT("lenses"), Lenses) || Lenses->Num() < 2 || Lenses->Num() > 512) return;

	TArray<FVector> Vertices, Normals;
	TArray<int32> Indices;
	FVector Centroid = FVector::ZeroVector;
	for (const auto& Lens : *Lenses)
	{
		const TArray<TSharedPtr<FJsonValue>>* Data = nullptr;
		if (!Lens->TryGetArray(Data) || Data->Num() != 6) return;
		double V[6];
		for (int32 I = 0; I < 6; ++I)
		{
			if (!(*Data)[I]->TryGetNumber(V[I]) || !FMath::IsFinite(V[I]) || FMath::Abs(V[I]) > 500) return;
		}
		if (V[3] <= 0 || V[4] <= 0) return;
		// A small standoff prevents z-fighting against a flush front panel.
		const FVector Center(V[0], V[1], V[2] - 0.1);
		Centroid += Center;
		const bool bRectangle = V[5] != 0;
		const int32 Sides = bRectangle ? 4 : 24;
		const int32 Start = Vertices.Add(Center);
		for (int32 I = 0; I < Sides; ++I)
		{
			const double Angle = UE_TWO_PI * I / Sides;
			const double X = bRectangle ? (I == 0 || I == 3 ? -1 : 1) : FMath::Cos(Angle);
			const double Y = bRectangle ? (I < 2 ? -1 : 1) : FMath::Sin(Angle);
			Vertices.Add(Center + FVector(X * V[3], Y * V[4], 0));
			Indices.Add(Start);
			Indices.Add(Start + 1 + I);
			Indices.Add(Start + 1 + (I + 1) % Sides);
		}
	}
	Normals.Init(-FVector::UpVector, Vertices.Num());
	EmitterFaces->CreateMeshSection_LinearColor(0, Vertices, Indices, Normals,
		TArray<FVector2D>(), TArray<FLinearColor>(), TArray<FProcMeshTangent>(), false);
	RepeatedLensCount = Lenses->Num();
	const FBox Envelope(Vertices);
	const FVector Size=Envelope.GetSize();
	const bool bSubstitute = (HeadMesh ? HeadMesh : BaseMesh) &&
		(HeadMesh ? HeadMesh : BaseMesh)->GetPathName().StartsWith(TEXT("/DMXFixtures/"));
	const bool bDotGrid = FixtureDefinitionId.ToString().Contains(TEXT("Exterior_Dot_"));
	const bool bShallowHead = HeadMesh && HeadMesh->GetBoundingBox().GetSize().Z*HeadMeshScale.Z<1.;
	// Do not cover complete authored optics or bridge unrelated angled banks.
	if (Size.Z<1.0 && (bSubstitute || bDotGrid || bShallowHead || FixtureDefinitionId.ToString().Contains(TEXT("IP_BLINDER_600"))))
	{
		const double PlateDepth = bShallowHead ? FMath::Clamp(-Envelope.Max.Z, .6, 25.) :
			FMath::Clamp(FMath::Min(Size.X,Size.Y)*.08,.45,1.8);
		TSAVApertures::AddPlate(EmitterFaces,HousingMaterial,Vertices,PlateDepth);
	}
	LensRoot->SetRelativeLocation(Centroid / RepeatedLensCount);
	LensRoot->SetRelativeRotation(FRotator(-90, 0, 0));
}

FIntPoint ATSAVDMXFixture::GetMatrixDimensions() const
{
	const auto* Patch=GetFixturePatch(); const auto* Mode=Patch ? Patch->GetActiveMode() : nullptr;
	if (!Mode || !Mode->bFixtureMatrixEnabled) return FIntPoint::ZeroValue;
	const auto& Matrix=Mode->FixtureMatrixConfig;
	if (Matrix.XCells<1 || Matrix.YCells<1 || static_cast<int64>(Matrix.XCells)*Matrix.YCells>512) return FIntPoint::ZeroValue;
	return FIntPoint(Matrix.XCells,Matrix.YCells);
}
FName ATSAVDMXFixture::MatrixAttributeKey(FIntPoint Cell, FName Attribute)
{
	return FName(*FString::Printf(TEXT("cell[%d,%d].%s"),Cell.X,Cell.Y,*CanonicalizeAttribute(Attribute)));
}
bool ATSAVDMXFixture::ParseMatrixAttributeKey(FName Key, FIntPoint& Cell, FName& Attribute)
{
	FString Text=Key.ToString();
	if (!Text.RemoveFromStart(TEXT("cell["),ESearchCase::IgnoreCase)) return false;
	FString Coordinate, Name, X, Y;
	if (!Text.Split(TEXT("]."),&Coordinate,&Name) || Name.IsEmpty() || !Coordinate.Split(TEXT(","),&X,&Y)
		|| !FDefaultValueHelper::ParseInt(X,Cell.X) || !FDefaultValueHelper::ParseInt(Y,Cell.Y) || Cell.X<0 || Cell.Y<0) return false;
	Attribute=FName(*CanonicalizeAttribute(FName(*Name))); return !Attribute.IsNone();
}
bool ATSAVDMXFixture::SetMatrixCellAttributes(FIntPoint Cell,const TMap<FName,float>& Attributes)
{
	const FIntPoint Dimensions=GetMatrixDimensions();
	if (Cell.X<0 || Cell.Y<0 || Cell.X>=Dimensions.X || Cell.Y>=Dimensions.Y) return false;
	FDMXNormalizedAttributeValueMap Values;
	for (const auto& Pair : Attributes) if (!Pair.Key.IsNone() && FMath::IsFinite(Pair.Value)) Values.Map.Add(FDMXAttributeName(MatrixAttributeKey(Cell,Pair.Key)),Pair.Value);
	ApplyAttributeValues(Values); return true;
}
USpotLightComponent* ATSAVDMXFixture::GetMatrixCellLight(FIntPoint Cell) const
{
	const FIntPoint Dimensions=GetMatrixDimensions(); const int32 Index=Cell.Y*Dimensions.X+Cell.X;
	return Cell.X>=0 && Cell.X<Dimensions.X && Cell.Y>=0 && Cell.Y<Dimensions.Y && MatrixLights.IsValidIndex(Index) ? MatrixLights[Index].Get() : nullptr;
}
bool ATSAVDMXFixture::ApplyMatrixOptics()
{
	const FIntPoint Dimensions=GetMatrixDimensions(); const int32 Count=Dimensions.X*Dimensions.Y;
	for (int32 I = Count; I < MatrixLights.Num(); ++I) MatrixLights[I]->SetVisibility(false);
	if (Count<1) return false;
	while (MatrixLights.Num()<Count) {
		auto* Light=NewObject<USpotLightComponent>(this,NAME_None,RF_Transient);
		Light->SetIntensityUnits(ELightUnits::Lumens);
		Light->SetMobility(EComponentMobility::Movable); Light->SetupAttachment(LensRoot); Light->RegisterComponent(); MatrixLights.Add(Light);
	}
	const auto& Attributes=GetFixturePatch()->GetActiveMode()->FixtureMatrixConfig.CellAttributes;
	const auto CellValue=[&](FIntPoint Cell,FName Attribute,float Default) {
		if (const float* Value=LastAttributeValues.Map.Find(FDMXAttributeName(MatrixAttributeKey(Cell,Attribute)))) return *Value;
		for (const auto& Entry : Attributes) if (CanonicalizeAttribute(Entry.Attribute.Name)==CanonicalizeAttribute(Attribute)) {
			const uint64 Max=Entry.GetNumChannels()>=4 ? MAX_uint32 : (1ULL<<(8*Entry.GetNumChannels()))-1;
			return FMath::Clamp(static_cast<float>(static_cast<double>(Entry.DefaultValue)/Max),0.0f,1.0f);
		}
		return Default;
	};
	for (int32 Y=0; Y<Dimensions.Y; ++Y) for (int32 X=0; X<Dimensions.X; ++X) {
		const FIntPoint Cell(X,Y); auto* Light=MatrixLights[Y*Dimensions.X+X].Get();
		Light->SetVisibility(true); Light->SetRelativeLocation(FVector(0,(X-(Dimensions.X-1)*0.5f)*CellSpacingCm.X,((Dimensions.Y-1)*0.5f-Y)*CellSpacingCm.Y));
		Light->SetRelativeRotation(FRotator::ZeroRotator);
		Light->SetIntensity(BeamLight->Intensity*CellValue(Cell,TEXT("Dimmer"),1)/Count);
		Light->SetLightColor(BeamLight->GetLightColor()*FLinearColor(CellValue(Cell,TEXT("Red"),1),CellValue(Cell,TEXT("Green"),1),CellValue(Cell,TEXT("Blue"),1)));
		Light->SetAttenuationRadius(BeamLight->AttenuationRadius); Light->SetOuterConeAngle(BeamLight->OuterConeAngle); Light->SetInnerConeAngle(BeamLight->InnerConeAngle);
		Light->SetCastShadows(Optics.bCastShadows); Light->SetUseInverseSquaredFalloff(true); Light->SetVolumetricScatteringIntensity(BeamLight->VolumetricScatteringIntensity);
		if (Light->bAllowMegaLights!=BeamLight->bAllowMegaLights)
		{
			Light->bAllowMegaLights=BeamLight->bAllowMegaLights;
			Light->MarkRenderStateDirty();
		}
		Light->SetLightFunctionFadeDistance(BeamLight->LightFunctionFadeDistance);
		Light->SetLightFunctionMaterial(BeamLight->LightFunctionMaterial);
	}
	BeamLight->SetIntensity(0); return true;
}
