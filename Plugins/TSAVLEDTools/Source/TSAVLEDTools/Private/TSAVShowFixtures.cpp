// Copyright TSAV. All Rights Reserved.
#include "TSAVShowFixtures.h"
#include "TSAVDMXFixture.h"
#include "TSAVDMXFixtureCatalog.h"
#include "Dom/JsonObject.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Library/DMXEntityFixtureType.h"
#include "Library/DMXEntityFixturePatch.h"
#include "Library/DMXLibrary.h"
#include "IO/DMXPortManager.h"
#include "IO/DMXInputPort.h"
#include "IO/DMXOutputPort.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "ProceduralMeshComponent.h"
#include "Components/SpotLightComponent.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "HAL/PlatformFileManager.h"

namespace TSAVShowFixtures
{
	struct FPiece
	{
		FString Role;
		int64 Start=0;
		int32 Vertices=0, Indices=0;
		int64 Bytes() const {return int64(Vertices)*24+int64(Indices)*4;}
	};
	struct FProfile { TArray<FPiece> Parts; FString Kind; };
	static TMap<FName,FProfile> Profiles;
	static FString MeshFile;
	using FObject=TSharedPtr<FJsonObject>;
	static FVector Vector(const FObject& O,const TCHAR* Field)
	{
		const auto& V=O->GetArrayField(Field);
		return V.Num()==3?FVector(V[0]->AsNumber(),V[1]->AsNumber(),V[2]->AsNumber()):FVector::ZeroVector;
	}

	// A single transient library owns template patches. Placed fixtures clone their
	// patch on edit. Saved shows retain both a stable profile ID and their exact mode.
	void Load(UTSAVDMXFixtureCatalog& Catalog,int32 FirstUniverse)
	{
		FString Data;
		for (const FString& Dir:{FPaths::RootDir()/TEXT("ShowFixtures"),FPaths::ProjectDir()/TEXT("Build/ShowFixtures")})
		{
			if(FFileHelper::LoadFileToString(Data,*(Dir/TEXT("Fixtures.json"))))
			{
				MeshFile=FPaths::ConvertRelativePathToFull(Dir/TEXT("Models.bin"));
				break;
			}
		}
		const int64 FileSize=IFileManager::Get().FileSize(*MeshFile);
		FObject Root;
		if(Data.IsEmpty()||FileSize<=0||!FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Data),Root)||
			!Root||Root->GetIntegerField(TEXT("version"))!=1||!Root->HasTypedField<EJson::Array>(TEXT("fixtures")))
		{
			UE_LOG(LogTemp,Warning,TEXT("ShowFixtures pack unavailable. Using built-in fixtures."));
			return;
		}
		Profiles.Reset();
		Catalog.ShowLibrary=NewObject<UDMXLibrary>(&Catalog,NAME_None,RF_Transient);
		if(auto* PortProperty=FindFProperty<FStructProperty>(UDMXLibrary::StaticClass(),TEXT("PortReferences")))
		{
			auto* Ports=PortProperty->ContainerPtrToValuePtr<FDMXLibraryPortReferences>(Catalog.ShowLibrary.Get());
			for(const auto& Port:FDMXPortManager::Get().GetInputPorts()) Ports->InputPortReferences.Emplace(Port->GetPortGuid(),true);
			for(const auto& Port:FDMXPortManager::Get().GetOutputPorts()) Ports->OutputPortReferences.Emplace(Port->GetPortGuid(),true);
			Catalog.ShowLibrary->UpdatePorts();
		}
		int32 Address=1;
		for(const auto& Entry:Root->GetArrayField(TEXT("fixtures")))
		{
			const auto O=Entry->AsObject();
			if(!O)continue;
			const FString Id=O->GetStringField(TEXT("id"));
			const int32 Span=O->GetIntegerField(TEXT("span"));
			if(!Id.StartsWith(TEXT("SX_"))||Id.Len()>160||Span<1||Span>512||Profiles.Contains(FName(*Id)))continue;
			FProfile Profile;
			for(const auto& P:O->GetArrayField(TEXT("parts")))
			{
				const auto Part=P->AsObject();
				FPiece S;
				S.Role=Part->GetStringField(TEXT("role"));
				S.Start=static_cast<int64>(Part->GetNumberField(TEXT("offset")));
				S.Vertices=Part->GetIntegerField(TEXT("vertices"));
				S.Indices=Part->GetIntegerField(TEXT("indices"));
				if(S.Start<0||S.Vertices<3||S.Vertices>2000000||S.Indices<3||S.Indices>6000000||
					S.Indices%3||S.Start>FileSize-S.Bytes()||Profile.Parts.Num()>=4||
					(S.Role!=TEXT("base")&&S.Role!=TEXT("yoke")&&S.Role!=TEXT("head")&&S.Role!=TEXT("lens")))
				{ Profile.Parts.Reset();break; }
				Profile.Parts.Add(S);
			}
			if(Profile.Parts.IsEmpty())continue;
			FTSAVDMXFixtureDefinition Def;
			Def.DefinitionId=FName(*Id);
			Def.SupplementSource=O->GetStringField(TEXT("source"));
			Def.ShowKind=Profile.Kind=O->GetStringField(TEXT("kind"));
			Def.DisplayName=FText::FromString(O->GetStringField(TEXT("name")));
			Def.Manufacturer=FText::FromString(O->GetStringField(TEXT("make")));
			Def.Revision=O->GetStringField(TEXT("revision"));
			Def.GDTFModeName=O->GetStringField(TEXT("mode"));
			Def.bUsesEmbeddedModel=O->GetBoolField(TEXT("embedded"));
			Def.bUsesPrimitiveFallback=O->GetBoolField(TEXT("fallback"));
			Def.bUsesInvalidProfileFallback=O->GetBoolField(TEXT("invalid"));
			O->TryGetBoolField(TEXT("unsafe"),Def.bReviewPatch);
			Def.PanMinDegrees=O->GetNumberField(TEXT("panMin"));Def.PanMaxDegrees=O->GetNumberField(TEXT("panMax"));
			Def.TiltMinDegrees=O->GetNumberField(TEXT("tiltMin"));Def.TiltMaxDegrees=O->GetNumberField(TEXT("tiltMax"));
			Def.PanPivotOffset=Vector(O,TEXT("pan")); Def.TiltPivotOffset=Vector(O,TEXT("tilt"));
			Def.LensOffset=Vector(O,TEXT("lens"));
			const FVector Dir=Vector(O,TEXT("beam"));
			Def.BeamRotation=FRotator(Dir.X,Dir.Y,Dir.Z);
			Def.SourceWatts=FMath::Clamp(O->GetNumberField(TEXT("watts")),0.,100000.);
			Def.MinimumBeamAngleDegrees=FMath::Clamp(O->GetNumberField(TEXT("beamMin")),1.,89.);
			Def.MaximumBeamAngleDegrees=FMath::Clamp(O->GetNumberField(TEXT("beamMax")),double(Def.MinimumBeamAngleDegrees),89.);
			FDMXFixtureMode Mode;
			Mode.ModeName=Def.GDTFModeName;
			Mode.ChannelSpan=Span;
			Mode.bAutoChannelSpan=false;
			TSet<FName> Names;
			TSet<int32> Used;
			for(const auto& F:O->GetArrayField(TEXT("functions")))
			{
				auto J=F->AsObject();
				const int32 First=J->GetIntegerField(TEXT("channel")), Size=J->GetIntegerField(TEXT("size"));
				FString Name=J->GetStringField(TEXT("name")).TrimStartAndEnd().Left(120);
				bool Ok=First>0&&First<=Span&&Size>0&&Size<=4&&First+Size-1<=Span;
				for(int32 I=0;Ok&&I<Size;++I) Ok=!Used.Contains(First+I);
				if(!Ok){Def.bReviewPatch=true;continue;}
				for(int32 I=0;I<Size;++I)Used.Add(First+I);
				FName Attribute(*Name);
				for(int32 N=2;Attribute.IsNone()||Names.Contains(Attribute);++N)
					Attribute=FName(*FString::Printf(TEXT("%s_%d"),*Name,N));
				Names.Add(Attribute);
				FDMXFixtureFunction Fn;
				Fn.Channel=First; Fn.Attribute=FDMXAttributeName(Attribute);Fn.FunctionName=Attribute.ToString();
				Fn.DataType=static_cast<EDMXFixtureSignalFormat>(Size-1);
				J->TryGetBoolField(TEXT("lsb"),Fn.bUseLSBMode);
				Mode.Functions.Add(Fn);
			}
			if(Mode.Functions.IsEmpty())
			{
				Def.bReviewPatch=true;
				FDMXFixtureFunction Fn;
				Fn.Attribute=FDMXAttributeName(FName(TEXT("Dimmer")));Fn.FunctionName=TEXT("Dimmer");Fn.Channel=1;
				Mode.Functions.Add(Fn);
			}
			Mode.Functions.Sort([](const FDMXFixtureFunction& A,const FDMXFixtureFunction& B){return A.Channel<B.Channel;});
			FDMXEntityFixtureTypeConstructionParams T;
			T.ParentDMXLibrary=Catalog.ShowLibrary;
			T.Modes.Add(Mode);
			auto* Type=UDMXEntityFixtureType::CreateFixtureTypeInLibrary(T,Id,false);
			if(!Type)continue;
			if(Address+Span-1>512){Address=1;++FirstUniverse;}
			FDMXEntityFixturePatchConstructionParams Params;
			Params.FixtureTypeRef=FDMXEntityFixtureTypeRef(Type);Params.UniverseID=FirstUniverse;Params.StartingAddress=Address;
			auto* Patch=UDMXEntityFixturePatch::CreateFixturePatchInLibrary(Params,Id+TEXT("_Patch"),false);
			if(!Patch)continue;
			Def.FixtureTypeId=Type->GetID(); Def.FixturePatchId=Patch->GetID(); Def.DMXLibrary=Catalog.ShowLibrary.Get();
			Def.ChannelSpan=Span;Def.Universe=FirstUniverse;Def.Address=Address;
			Address+=Span;
			Profiles.Add(Def.DefinitionId,MoveTemp(Profile));
			Catalog.Fixtures.Add(MoveTemp(Def));
		}
		UE_LOG(LogTemp,Display,TEXT("TSAV_SHOW_FIXTURES loaded=%d catalog=%d"),Profiles.Num(),Catalog.Fixtures.Num());
	}
}

bool ATSAVDMXFixture::LoadShowParts()
{
	using namespace TSAVShowFixtures;
	if(LoadedShowId==FixtureDefinitionId && bShowReady && !ShowParts.IsEmpty())return true;
	for(auto& Part:ShowParts) if(IsValid(Part))Part->DestroyComponent();
	ShowParts.Reset();
	LoadedShowId=NAME_None;
	bAccessory=false; bPixelsOnly=false;
	BeamLight->SetVisibility(true);
	const FProfile* Profile=Profiles.Find(FixtureDefinitionId);
	if(!Profile && FixtureDefinitionId.ToString().StartsWith(TEXT("SX_")))
	{
		UTSAVDMXFixtureCatalog::DefaultCatalogPath.TryLoad();
		Profile=Profiles.Find(FixtureDefinitionId);
	}
	if(!Profile)return false;
	bAccessory=Profile->Kind==TEXT("Other");
	bPixelsOnly=Profile->Kind==TEXT("Pixels");
	TUniquePtr<FArchive> File(IFileManager::Get().CreateFileReader(*MeshFile));
	if(!File)return false;
	for(const FPiece& Piece:Profile->Parts)
	{
		File->Seek(Piece.Start);
		TArray<float> Buffer;
		Buffer.SetNumUninitialized(Piece.Vertices*6);
		File->Serialize(Buffer.GetData(),Buffer.Num()*sizeof(float));
		TArray<int32> Indices;Indices.SetNumUninitialized(Piece.Indices);
		File->Serialize(Indices.GetData(),Indices.Num()*sizeof(int32));
		if(File->IsError()||Indices.ContainsByPredicate([&](int32 I){return I<0||I>=Piece.Vertices;}))return false;
		TArray<FVector> Pos,Normals;
		Pos.Reserve(Piece.Vertices);Normals.Reserve(Piece.Vertices);
		FBox Bound(ForceInit);
		for(int32 I=0;I<Buffer.Num();I+=6)
		{
			for(int32 J=0;J<6;++J)if(!FMath::IsFinite(Buffer[I+J]))return false;
			FVector P(Buffer[I],Buffer[I+1],Buffer[I+2]);
			if(P.GetAbsMax()>100000)return false;
			Bound+=P;Pos.Add(P);Normals.Emplace(Buffer[I+3],Buffer[I+4],Buffer[I+5]);
		}
		if(!Bound.IsValid||Bound.GetSize().GetAbsMax()<.001)return false;
		auto* Part=NewObject<UProceduralMeshComponent>(this,NAME_None,RF_Transient);
		Part->SetupAttachment(Piece.Role==TEXT("base")?ModelRoot.Get():Piece.Role==TEXT("yoke")?PanPivot.Get():TiltPivot.Get());
		Part->ComponentTags.Add(TEXT("ShowFixture"));
		Part->ComponentTags.Add(FName(*Piece.Role));
		Part->SetMobility(EComponentMobility::Movable);
		Part->SetGenerateOverlapEvents(false);
		Part->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
		Part->SetCollisionResponseToAllChannels(ECR_Ignore);
		Part->SetCollisionResponseToChannel(ECC_Visibility,ECR_Block);
		Part->bUseComplexAsSimpleCollision=false;
		Part->CreateMeshSection_LinearColor(0,Pos,Indices,Normals,TArray<FVector2D>(),TArray<FLinearColor>(),TArray<FProcMeshTangent>(),false);
		// Only cook a small query hull per articulated piece, not every triangle.
		const FVector Center=Bound.GetCenter(), Extent=Bound.GetExtent().ComponentMax(FVector(.4));
		TArray<FVector> Hull;
		for(int X:{-1,1})for(int Y:{-1,1})for(int Z:{-1,1})Hull.Add(Center+Extent*FVector(X,Y,Z));
		Part->AddCollisionConvexMesh(Hull);
		if(!bAccessory && Piece.Role==TEXT("lens")&&LensMaterial)
		{
			if(!DynamicLens) DynamicLens=UMaterialInstanceDynamic::Create(LensMaterial,this);
			Part->SetMaterial(0,DynamicLens);Part->SetCastShadow(false);
		}
		else if(HousingMaterial) Part->SetMaterial(0,HousingMaterial);
		Part->RegisterComponent();
		ShowParts.Add(Part);
	}
	LoadedShowId=FixtureDefinitionId;
	return !ShowParts.IsEmpty();
}
