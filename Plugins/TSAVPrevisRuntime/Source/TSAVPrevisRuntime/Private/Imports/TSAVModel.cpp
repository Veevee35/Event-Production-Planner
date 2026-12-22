// Copyright TSAV. All Rights Reserved.
#include "Imports/TSAVModel.h"
#include "Imports/TSAVFilePicker.h"

#include "AssetRegistry/IAssetRegistry.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformProcess.h"
#include "Interaction/TSAVSceneObjectComponent.h"
#include "JsonObjectConverter.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Misc/Base64.h"
#include "Misc/Compression.h"
#include "Misc/Crc.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "ProceduralMeshComponent.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "StaticMeshResources.h"

namespace TSAVImports
{
    constexpr int32 MaxTriangles=500000;
    constexpr int32 HeaderBytes=16;
    constexpr int32 FaceBytes=40;
    constexpr int32 MaxBytes=HeaderBytes+MaxTriangles*FaceBytes;

    // TSM1 stream is little-endian, header followed by triangles with a diffuse RGBA.
    struct FHeader { uint32 Magic; int32 Count; float Units; uint32 UpAxis; };
    struct FTriangle { FVector3f P[3]; uint8 R,G,B,A; };
    static_assert(sizeof(FHeader)==HeaderBytes && sizeof(FTriangle)==FaceBytes);

    static bool Inspect(const TArray<uint8>& Bytes,FHeader& Header,FBox& Bounds)
    {
        if (Bytes.Num()<HeaderBytes) return false;
        FMemory::Memcpy(&Header,Bytes.GetData(),HeaderBytes);
        if (Header.Magic!=0x314D5354 || Header.Count<1 || Header.Count>MaxTriangles ||
            !(Header.Units>0 && Header.Units<=100) || Header.UpAxis>1 ||
            Bytes.Num()!=HeaderBytes+Header.Count*FaceBytes) return false;
        Bounds.Init();
        for (int32 I=0; I<Header.Count; ++I)
        {
            FTriangle Face;
            FMemory::Memcpy(&Face,Bytes.GetData()+HeaderBytes+I*FaceBytes,FaceBytes);
            for (const FVector3f& P : Face.P)
            {
                if (P.ContainsNaN() || P.GetAbsMax()>1.e10f) return false;
                Bounds+=FVector(P);
            }
        }
        return Bounds.IsValid && Bounds.GetSize().GetMax()>0.;
    }

    static bool Decode(const FTSAVModelSpec& Spec,TArray<uint8>& Bytes,FBox& Bounds)
    {
        if (Spec.Triangles<1 || Spec.Triangles>MaxTriangles || Spec.Payload.Len()>MaxBytes*2) return false;
        const int32 Size=HeaderBytes+FaceBytes*Spec.Triangles;
        TArray<uint8> Zipped;
        Bytes.SetNumZeroed(Size);
        FHeader Header;
        return FBase64::Decode(Spec.Payload,Zipped) && !Zipped.IsEmpty() &&
            FCompression::UncompressMemory(NAME_Zlib,Bytes.GetData(),Size,Zipped.GetData(),Zipped.Num()) &&
            Inspect(Bytes,Header,Bounds) && Bounds.GetSize().Equals(Spec.SourceSize,.001);
    }

    // Source-to-picker transforms are signed permutations. Opposite corners remain
    // opposite corners, even if a new up axis or quarter turn swaps min and max.
    static FVector Orient(const FTSAVModelSpec& Spec,FVector Point)
    {
        if (Spec.CookedPath.IsEmpty())
            Point=Spec.bYUp?FVector(-Point.Z,Point.X,Point.Y):FVector(Point.Y,Point.X,Point.Z);
        for (int32 I=0; I<(Spec.Turns&3); ++I) Point=FVector(-Point.Y,Point.X,Point.Z);
        return Point;
    }

    static FVector SourceFraction(const FTSAVModelSpec& Spec,FVector Point)
    {
        for (int32 I=0; I<(Spec.Turns&3); ++I) Point=FVector(Point.Y,1.-Point.X,Point.Z);
        if (Spec.CookedPath.IsEmpty())
            Point=Spec.bYUp?FVector(Point.Y,Point.Z,1.-Point.X):FVector(Point.Y,Point.X,Point.Z);
        return Point.ComponentMin(FVector::OneVector).ComponentMax(FVector::ZeroVector);
    }

    static FString Tool()
    {
#if PLATFORM_WINDOWS
        const FString Relative=TEXT("TSAVModelTools/TSAVSketchUp.exe");
#else
        const FString Relative=TEXT("TSAVModelTools/TSAVSketchUp");
#endif
        FString Path=FPaths::ConvertRelativePathToFull(FPaths::RootDir()/Relative);
        if (!FPaths::FileExists(Path))
            Path=FPaths::ConvertRelativePathToFull(FPaths::ProjectDir()/TEXT("Build")/Relative);
        return Path;
    }

    static bool Convert(const FString& Path,TArray<uint8>& Bytes,FString& Name,FString& Error)
    {
        const FString Executable=Tool();
        if (!FPaths::FileExists(Executable))
        {
            Error=TEXT("Model converter missing. Restore TSAVModelTools next to the app, or choose a packaged Unreal mesh.");
            return false;
        }
        const FString Dir=FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir()/TEXT("ModelImport"));
        IFileManager& Files=IFileManager::Get();
        Files.MakeDirectory(*Dir,true);
        const FString Temp=Dir/(FGuid::NewGuid().ToString(EGuidFormats::Digits)+TEXT(".tsm"));
        const FString NameFile=Temp+TEXT(".name");
        FString Selected=Path;
#if PLATFORM_MAC || PLATFORM_LINUX
        if (Selected.IsEmpty() && !TSAVFiles::Choose(Selected,Error)) return false;
#endif
        const FString Source=Selected.IsEmpty()?TEXT("pick"):FPaths::ConvertRelativePathToFull(Selected);
        if (Source.Contains(TEXT("\"")) || (!Selected.IsEmpty() && !FPaths::FileExists(Source)))
        {
            Error=TEXT("Select an existing 3D file.");
            return false;
        }
        const FString Args=FString::Printf(TEXT("\"%s\" \"%s\""),*Source,*Temp);
        int32 Code=-1;
        FString StdOut,StdErr;
        bool bOK=FPlatformProcess::ExecProcess(*Executable,*Args,&Code,&StdOut,&StdErr,nullptr,true) && Code==0 &&
            Files.FileSize(*Temp)>HeaderBytes && Files.FileSize(*Temp)<=MaxBytes &&
            FFileHelper::LoadFileToArray(Bytes,*Temp);
        if (bOK)
        {
            if (Selected.IsEmpty()) bOK=FFileHelper::LoadFileToString(Name,*NameFile);
            else Name=FPaths::GetBaseFilename(Selected);
        }
        Files.Delete(*Temp);
        Files.Delete(*NameFile);
        if (!bOK && Code!=3)
        {
            Error=StdErr.TrimStartAndEnd().Left(240);
            if (Error.IsEmpty()) Error=TEXT("The converter could not read this model. Check the file, or export an uncompressed GLB.");
        }
        return bOK;
    }

    static UStaticMesh* Mesh(const FString& Path)
    {
        // A saved document cannot request arbitrary object loads.
        if (Path.IsEmpty() || Path.Len()>1024) return nullptr;
        TArray<FString> Paths;
        FTSAVModelSpec::Meshes(Paths);
        return Paths.Contains(Path)?LoadObject<UStaticMesh>(nullptr,*Path):nullptr;
    }
}

void FTSAVModelSpec::Meshes(TArray<FString>& Result)
{
    Result.Reset();
    auto* Registry=IAssetRegistry::Get();
    if (!Registry) return;
    TArray<FAssetData> Found;
    Registry->GetAssetsByClass(UStaticMesh::StaticClass()->GetClassPathName(),Found);
    for (const auto& Entry:Found)
    {
        FString Path=Entry.GetObjectPathString();
        if (Path.StartsWith(TEXT("/Engine/")) && !Path.StartsWith(TEXT("/Engine/BasicShapes/"))) continue;
        if (Path.Contains(TEXT("/Editor/")) || Path.Contains(TEXT("/Developers/")) ||
            Path.Contains(TEXT("/EngineResources/")) || Path.Contains(TEXT("/__External"))) continue;
        Result.Add(MoveTemp(Path));
    }
    Result.Sort();
}

bool FTSAVModelSpec::Import(const FString& Path,bool bIsStage,FTSAVModelSpec& Result,FString& Error)
{
    using namespace TSAVImports;
    Error.Reset();
    TArray<uint8> Bytes;
    FTSAVModelSpec Value;
    if (!Convert(Path,Bytes,Value.Name,Error)) return false;
    FHeader Header;
    FBox Bounds(ForceInit);
    if (!Inspect(Bytes,Header,Bounds))
    {
        Error=TEXT("No usable geometry. Check the export and try again.");
        return false;
    }
    Value.Name=Value.Name.TrimStartAndEnd().Left(96);
    if (Value.Name.IsEmpty()) Value.Name=bIsStage?TEXT("Custom stage"):TEXT("Custom room");
    Value.Key=FString::Printf(TEXT("model-%08x"),FCrc::MemCrc32(Bytes.GetData(),Bytes.Num()));
    Value.bStage=bIsStage;
    Value.bInventory=bIsStage;
    Value.SourceSize=Bounds.GetSize();
    Value.Triangles=Header.Count;
    Value.UnitCm=Header.Units;
    Value.bYUp=Header.UpAxis==1;
    int64 Capacity=0;
    TArray<uint8> Zipped;
    if (FCompression::CompressMemoryBound(NAME_Zlib,Capacity,Bytes.Num()) && Capacity>0 && Capacity<=MaxBytes*2)
    {
        Zipped.SetNumUninitialized(static_cast<int32>(Capacity));
        if (FCompression::CompressMemory(NAME_Zlib,Zipped.GetData(),Capacity,Bytes.GetData(),Bytes.Num()))
            Value.Payload=FBase64::Encode(Zipped.GetData(),static_cast<uint32>(Capacity));
    }
    if (Value.Payload.IsEmpty())
    {
        Error=TEXT("The model could not be embedded. Try reducing the triangle count.");
        return false;
    }
    Result=MoveTemp(Value);
    return true;
}

bool FTSAVModelSpec::UseMesh(const FString& Path,bool bIsStage,FTSAVModelSpec& Result,FString& Error)
{
    Error.Reset();
    UStaticMesh* Static=TSAVImports::Mesh(Path);
    if (!Static || Static->GetBoundingBox().GetSize().GetMax()<=0)
    {
        Error=TEXT("Choose a static mesh included with this build.");
        return false;
    }
    FTSAVModelSpec Value;
    Value.CookedPath=Path;
    Value.Name=Static->GetName().Left(96);
    Value.Key=FString::Printf(TEXT("unreal-%08x"),FCrc::StrCrc32(*Path));
    Value.SourceSize=Static->GetBoundingBox().GetSize();
    Value.bStage=bIsStage;
    Value.bInventory=bIsStage;
    Result=MoveTemp(Value);
    return true;
}

FVector FTSAVModelSpec::SizeCm() const
{
    return TSAVImports::Orient(*this,SourceSize).GetAbs()*(UnitCm*Multiplier);
}

bool FTSAVModelSpec::HasRoomBounds() const
{
    if (Version!=2 || bStage || RoomFractions.Num()!=6) return false;
    for (int32 Axis=0; Axis<3; ++Axis)
    {
        const double A=RoomFractions[Axis],B=RoomFractions[Axis+3];
        if (!(A>=0. && B<=1. && A<B)) return false;
    }
    return true;
}

FBox FTSAVModelSpec::RoomBoundsCm() const
{
    const FVector Size=SizeCm();
    if (!HasRoomBounds()) return FBox(FVector::ZeroVector,Size);
    FBox Box(ForceInit);
    for (int32 I : {0,3})
    {
        const FVector P(RoomFractions[I],RoomFractions[I+1],RoomFractions[I+2]);
        Box+=(TSAVImports::Orient(*this,P-FVector(.5))+FVector(.5))*Size;
    }
    return Box;
}

namespace TSAVImports
{
    // Relabel the physical axes by a quarter turn so the row direction stays
    // closest to the chosen upstage. Only the residual angle affects coverage.
    static int32 NearestTurn(double Bearing)
    {
        return FMath::RoundToInt32(Bearing/90.);
    }

    static FVector WallSize(const FVector& Size,double Bearing)
    {
        return (NearestTurn(Bearing)&1)?FVector(Size.Y,Size.X,Size.Z):Size;
    }
}

FVector FTSAVModelSpec::InteriorSizeCm() const
{
    return TSAVImports::WallSize(RoomBoundsCm().GetSize(),UpstageDeg);
}

double FTSAVModelSpec::InteriorYaw() const
{
    return 90.*TSAVImports::NearestTurn(UpstageDeg)-UpstageDeg;
}

FVector FTSAVModelSpec::LayoutFor(const FVector& PickerSize,double Bearing)
{
    const FVector Wall=TSAVImports::WallSize(PickerSize,Bearing);
    const double Angle=FMath::DegreesToRadians(FMath::Abs(90.*TSAVImports::NearestTurn(Bearing)-Bearing));
    if (Angle<=UE_DOUBLE_SMALL_NUMBER) return Wall;
    // Maximize the rectangle inside C*x+S*y <= depth and S*x+C*y <= width.
    // In a long room only the short wall constrains the optimum. This case
    // also covers a diagonal in a square room without dividing by cos(90).
    const double S=FMath::Sin(Angle),C=FMath::Cos(Angle);
    const double Short=FMath::Min(Wall.X,Wall.Y);
    if (Short<=2.*C*S*FMath::Max(Wall.X,Wall.Y) || C-S<1.e-8)
    {
        const double A=Short/(2.*C),B=Short/(2.*S);
        return Wall.X<=Wall.Y?FVector(A,B,Wall.Z):FVector(B,A,Wall.Z);
    }
    const double Divisor=C*C-S*S;
    return FVector((C*Wall.X-S*Wall.Y)/Divisor,(C*Wall.Y-S*Wall.X)/Divisor,Wall.Z);
}

bool FTSAVModelSpec::MapPerimeter(double CenterX,double SetbackCm,FVector& Position,FVector& Outward,FVector& Target,bool bManual) const
{
    if (!HasRoomBounds() || FMath::IsNearlyZero(InteriorYaw(),1.e-7)) return false;
    const FVector Half=InteriorSizeCm()*.5,Plan=LayoutSizeCm()*.5;
    if (FMath::Min(Plan.X,Plan.Y)<=SetbackCm || SetbackCm<0.) return false;
    const FTransform Frame(FRotator(0,InteriorYaw(),0),FVector(CenterX,0,0));
    FVector P;
    if (bManual)
    {
        P=Frame.InverseTransformPosition(Position);
        Outward=Half.X-FMath::Abs(P.X)<=Half.Y-FMath::Abs(P.Y)?
            FVector(P.X<0 ? -1 : 1,0,0):FVector(0,P.Y<0 ? -1 : 1,0);
    }
    else
    {
        // Transfer the relative distance along each wall, preserving the
        // perpendicular setback even when the event footprint is much smaller.
        P=Position-Frame.GetLocation();
        for(int32 Axis=0; Axis<2; ++Axis)
        {
            const double Radius=Half[Axis]-SetbackCm;
            P[Axis]=Outward[Axis]!=0 ? Outward[Axis]*Radius :
                FMath::Clamp(P[Axis]/(Plan[Axis]-SetbackCm),-1.,1.)*Radius;
        }
        Position=Frame.TransformPosition(P);
    }
    const int32 Axis=Outward.X!=0?0:1;
    P[Axis]=Outward[Axis]*Half[Axis];
    P.Z=Target.Z;
    Target=Frame.TransformPosition(P);
    Outward=Frame.TransformVectorNoScale(Outward);
    return true;
}

bool FTSAVModelSpec::SetRoomBoundsCm(const FBox& Bounds)
{
    const FVector Size=SizeCm();
    if (bStage || Empty() || !Bounds.IsValid || Bounds.Min.ContainsNaN() || Bounds.Max.ContainsNaN() ||
        Size.ContainsNaN() || Size.GetMin()<1. || Bounds.Min.GetMin()<-.001 || (Bounds.Max-Size).GetMax()>.001)
        return false;
    const FVector Min=Bounds.Min.ComponentMax(FVector::ZeroVector), Max=Bounds.Max.ComponentMin(Size);
    if ((Max-Min).GetMin()<1.-UE_DOUBLE_SMALL_NUMBER) return false;
    const FVector A=TSAVImports::SourceFraction(*this,Min/Size), B=TSAVImports::SourceFraction(*this,Max/Size);
    const FVector Low=A.ComponentMin(B), High=A.ComponentMax(B);
    RoomFractions={Low.X,Low.Y,Low.Z,High.X,High.Y,High.Z};
    Version=2;
    return true;
}

void FTSAVModelSpec::ResetRoomBounds()
{
    RoomFractions.Reset();
    UpstageDeg=0.;
    Version=1;
}

bool FTSAVModelSpec::Valid() const
{
    const bool bMesh=!CookedPath.IsEmpty();
    if (!(UpstageDeg>=0. && UpstageDeg<360.) || (Version==1 && UpstageDeg!=0.)) return false;
    if (Name.TrimStartAndEnd().IsEmpty() || Name.Len()>96 || Key.TrimStartAndEnd().IsEmpty() || Key.Len()>96 ||
        !(MassKg>=0 && MassKg<=1000000) || !(Multiplier>=0.000001 && Multiplier<=1000000) ||
        !(UnitCm>=.01 && UnitCm<=1000) || Turns<0 || Turns>3 || SourceSize.ContainsNaN() || SourceSize.GetMin()<0 ||
        SizeCm().ContainsNaN() || SizeCm().GetMax()<.01 || SizeCm().GetMax()>2000000.) return false;
    if (Version==1 ? !RoomFractions.IsEmpty() : (!HasRoomBounds() || InteriorSizeCm().GetMin()<1.-UE_DOUBLE_SMALL_NUMBER)) return false;
    return bMesh?(Payload.IsEmpty() && Triangles==0 && !bYUp && CookedPath.Len()<=1024):
        (!Payload.IsEmpty() && Payload.Len()<=TSAVImports::MaxBytes*2 && Triangles>0 && Triangles<=TSAVImports::MaxTriangles);
}

bool FTSAVModelSpec::RoomTrianglesCm(TArray<FVector>& Vertices) const
{
    using namespace TSAVImports;
    Vertices.Reset();
    if (bStage || Empty() || SourceSize.ContainsNaN() || SizeCm().ContainsNaN() || SizeCm().GetMax()>2000000.) return false;
    const double Scale=UnitCm*Multiplier;
    const FVector Half=SizeCm()*.5;
    auto Add=[&](const FVector& Point,const FVector& Center)
    {
        Vertices.Add(Orient(*this,Point-Center)*Scale+Half);
    };
    if (CookedPath.IsEmpty())
    {
        TArray<uint8> Bytes;
        FBox Bounds(ForceInit);
        if (!Decode(*this,Bytes,Bounds)) return false;
        const FVector Center=Bounds.GetCenter();
        Vertices.Reserve(Triangles*3);
        for (int32 I=0; I<Triangles; ++I)
        {
            FTriangle Face;
            FMemory::Memcpy(&Face,Bytes.GetData()+HeaderBytes+I*FaceBytes,FaceBytes);
            for (const FVector3f& Point:Face.P) Add(FVector(Point),Center);
        }
        return true;
    }
    // Cooked GPU-only assets can still be calibrated using the numeric or draggable planes.
    const UStaticMesh* Static=IsInGameThread()?Mesh(CookedPath):nullptr;
    const auto* Data=Static?Static->GetRenderData():nullptr;
    const auto* LOD=Data?Data->GetCurrentFirstLOD(0):nullptr;
    if (!LOD || !LOD->IndexBuffer.GetAllowCPUAccess() || !LOD->IndexBuffer.GetIndexDataSize()) return false;
    const auto& Positions=LOD->VertexBuffers.PositionVertexBuffer;
    if (!Positions.GetVertexData() || !Positions.GetAllowCPUAccess()) return false;
    const auto Indices=LOD->IndexBuffer.GetArrayView();
    if (!Indices.Num() || Indices.Num()>MaxTriangles*3 || Indices.Num()%3) return false;
    const FVector Center=Static->GetBoundingBox().GetCenter();
    Vertices.Reserve(Indices.Num());
    for (int32 I=0; I<Indices.Num(); ++I)
    {
        const uint32 Index=Indices[I];
        if (Index>=Positions.GetNumVertices()) { Vertices.Reset();return false; }
        Add(FVector(Positions.VertexPosition(Index)),Center);
    }
    return true;
}

bool FTSAVModelSpec::FromJson(const FString& Json,FTSAVModelSpec& Result)
{
    if (Json.Len()<=2 || Json.Len()>48*1024*1024) return false;
    TSharedPtr<FJsonObject> Object;
    if (!FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Json),Object) || !Object.IsValid()) return false;
    // Legacy models put the top of the picker upstage. Preserve strict validation on pre-existing fields.
    double ModelVersion=0.;
    if (!Object->TryGetNumberField(TEXT("version"),ModelVersion) || (ModelVersion!=1. && ModelVersion!=2.)) return false;
    if (ModelVersion==1. && !Object->HasField(TEXT("roomFractions")))
        Object->SetArrayField(TEXT("roomFractions"),TArray<TSharedPtr<FJsonValue>>{});
    if (!Object->HasField(TEXT("upstageDeg"))) Object->SetNumberField(TEXT("upstageDeg"),0.);
    if (!Object->HasTypedField<EJson::Number>(TEXT("upstageDeg"))) return false;
    const TArray<TSharedPtr<FJsonValue>>* Limits=nullptr;
    if (!Object->TryGetArrayField(TEXT("roomFractions"),Limits) || Limits->Num()!=(ModelVersion==1. ? 0 : 6)) return false;
    for (const auto& Limit : *Limits)
        if (!Limit.IsValid() || Limit->Type!=EJson::Number) return false;
    FTSAVModelSpec Value;
    if (!FJsonObjectConverter::JsonObjectToUStruct(Object.ToSharedRef(),&Value,0,0,true) || !Value.Valid()) return false;
    Result=MoveTemp(Value);
    return true;
}

FTransform ATSAVModel::GetInteriorFrame() const
{
    const FTransform Local(FRotator(0,Spec.InteriorYaw(),0),FVector::ZeroVector);
    return Local*GetActorTransform();
}

FBox ATSAVModel::GetInteriorWorldBounds() const
{
    const FVector Size=Spec.InteriorSizeCm();
    const FVector Corner(-Size.X*.5,-Size.Y*.5,0.);
    return FBox(Corner,Corner+Size).TransformBy(GetInteriorFrame());
}

#if !UE_BUILD_SHIPPING
bool FTSAVModelSpec::CheckRoomBounds()
{
    FTSAVModelSpec Model;
    Model.Name=Model.Key=TEXT("Bounds review");
    Model.Triangles=1;
    Model.Payload=TEXT("test");
    Model.SourceSize=FVector(400,300,100);
    auto Matches=[&](FVector Low,FVector High)
    {
        const FBox B=Model.RoomBoundsCm();
        return Model.Valid() && B.Min.Equals(Low,.0001) && B.Max.Equals(High,.0001) &&
            Model.InteriorSizeCm().Equals(High-Low,.0001);
    };
    if (Model.HasRoomBounds() || !Matches(FVector::ZeroVector,FVector(300,400,100))) return false;
    const FBox Room(FVector(10,30,5),FVector(280,340,90));
    if (!Model.SetRoomBoundsCm(Room) || !Model.HasRoomBounds() || !Matches(Room.Min,Room.Max)) return false;
    if (Model.SetRoomBoundsCm(FBox(FVector(-3,0,0),Room.Max)) ||
        Model.SetRoomBoundsCm(FBox(Room.Min,FVector(100,200,5))) || !Matches(Room.Min,Room.Max)) return false;
    Model.Turns=1;
    Model.Multiplier=2.;
    if (!Matches(FVector(120,20,10),FVector(740,560,180))) return false;
    Model.UnitCm=.5;
    Model.bYUp=true;
    Model.Turns=0;
    if (!Matches(FVector(10,30,10),FVector(95,340,280))) return false;
    for (int32 I=0; I<4; ++I)
    {
        Model.Turns=I;
        const auto Before=Model.RoomFractions;
        if (!Model.SetRoomBoundsCm(Model.RoomBoundsCm())) return false;
        for (int32 J=0; J<6; ++J)
            if (!FMath::IsNearlyEqual(Before[J],Model.RoomFractions[J],1.e-8)) return false;
    }
    Model.Turns=0;
    Model.bYUp=false;
    if (!Matches(Room.Min,Room.Max)) return false;
    FString Json;
    FTSAVModelSpec Read;
    if (!FJsonObjectConverter::UStructToJsonObjectString(Model,Json) || !FromJson(Json,Read) ||
        !Read.HasRoomBounds() || !Read.InteriorSizeCm().Equals(Room.GetSize(),.0001)) return false;
    Read.RoomFractions.Pop();
    if (Read.Valid()) return false;
    const auto OldSurface=MakeShared<FJsonObject>();
    if (!FJsonObjectConverter::UStructToJsonObject(StaticStruct(),&Model,OldSurface)) return false;
    OldSurface->RemoveField(TEXT("upstageDeg"));
    Json.Reset();
    if (!FJsonSerializer::Serialize(OldSurface,TJsonWriterFactory<>::Create(&Json)) ||
        !FromJson(Json,Read) || !Read.HasRoomBounds() || Read.UpstageDeg!=0.) return false;
    for (const double Bearing : {0.,90.,180.,270.,17.25,45.,71.,135.,200.,315.,359.8})
    {
        Model.UpstageDeg=Bearing;
        Json.Reset();
        if (!FJsonObjectConverter::UStructToJsonObjectString(Model,Json) || !FromJson(Json,Read) ||
            !FMath::IsNearlyEqual(Read.UpstageDeg,Bearing,1.e-7) || !Read.RoomBoundsCm().Min.Equals(Room.Min,.001) ||
            !Read.RoomBoundsCm().Max.Equals(Room.Max,.001)) return false;
        const FVector Layout=Read.LayoutSizeCm();
        if (Layout.GetMin()<=0. || !FMath::IsNearlyEqual(Layout.Z,Room.GetSize().Z)) return false;
        if (Read.InteriorYaw()==0. && !Layout.Equals(Read.InteriorSizeCm(),.001)) return false;
        // All four corners of the event rectangle must be inside picked walls.
        for (double X:{-.5,.5})for (double Y:{-.5,.5})
        {
            const FVector P=FRotator(0,Bearing,0).RotateVector(Layout*FVector(X,Y,0));
            if ((P.GetAbs()-Room.GetExtent()).GetMax()>.001) return false;
        }
        if (Read.InteriorYaw()==0.) continue;
        for (FVector N:{FVector::ForwardVector,-FVector::ForwardVector,FVector::RightVector,-FVector::RightVector})
        {
            const FVector Center(-432.,0.,0.);
            FVector P=Center+N*(Layout*.5-FVector(30.48)),T(0.,0.,60.);
            if (!Read.MapPerimeter(Center.X,30.48,P,N,T) || !FMath::IsNearlyEqual(T.Z,60.) ||
                !(T-P-FVector(0,0,60)).Equals(N*30.48,.001)) return false;
            const FVector Local=FRotator(0,Bearing,0).RotateVector(T-Center-FVector(0,0,60));
            if (!FMath::IsNearlyZero((Local.GetAbs()-Room.GetExtent()).GetMax(),.001)) return false;
            P=Center;
            if (!Read.MapPerimeter(Center.X,30.48,P,N,T,true) || !P.Equals(Center,.001)) return false;
        }
    }
    Model.UpstageDeg=360.;
    if (Model.Valid()) return false;
    Model.ResetRoomBounds();
    if (Model.UpstageDeg!=0. || !Matches(FVector::ZeroVector,FVector(300,400,100))) return false;
    const auto Legacy=MakeShared<FJsonObject>();
    if (!FJsonObjectConverter::UStructToJsonObject(StaticStruct(),&Model,Legacy)) return false;
    Legacy->RemoveField(TEXT("roomFractions"));
    Legacy->RemoveField(TEXT("upstageDeg"));
    Json.Reset();
    if (!FJsonSerializer::Serialize(Legacy,TJsonWriterFactory<>::Create(&Json)) ||
        !FromJson(Json,Read) || Read.HasRoomBounds() || Read.Version!=1) return false;
    Model.bStage=true;
    return !Model.SetRoomBoundsCm(Room);
}
#endif

ATSAVModel::ATSAVModel()
{
    PrimaryActorTick.bCanEverTick=false;
    SetRootComponent(CreateDefaultSubobject<USceneComponent>(TEXT("Root")));
    Geometry=CreateDefaultSubobject<UProceduralMeshComponent>(TEXT("Embedded model"));
    Asset=CreateDefaultSubobject<UStaticMeshComponent>(TEXT("Unreal mesh"));
    for (UPrimitiveComponent* Part : {static_cast<UPrimitiveComponent*>(Geometry.Get()),static_cast<UPrimitiveComponent*>(Asset.Get())})
    {
        Part->SetupAttachment(RootComponent);
        Part->SetMobility(EComponentMobility::Movable);
        Part->SetCollisionProfileName(TEXT("BlockAll"));
        Part->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
        Part->SetCanEverAffectNavigation(false);
    }
    Geometry->bUseComplexAsSimpleCollision=true;
    CreateDefaultSubobject<UTSAVSceneObjectComponent>(TEXT("Scene identity"));
}

bool ATSAVModel::Configure(const FTSAVModelSpec& Value)
{
    using namespace TSAVImports;
    if (!Value.Valid()) return false;
    const double Scale=Value.UnitCm*Value.Multiplier;
    // The model rotates about the selected floor center. Keep picker-space
    // geometry and surface offsets intact when the event bearing changes.
    const FRotator ToEvent(0.,-Value.UpstageDeg,0.);
    const FRotator Rotation(0.,90.*Value.Turns-Value.UpstageDeg,0.);
    const FBox Room=Value.RoomBoundsCm();
    FVector Pivot=Room.GetCenter();
    Pivot.Z=Room.Min.Z;
    const FVector Offset=Value.SizeCm()*.5-Pivot;
    if (!Value.CookedPath.IsEmpty())
    {
        UStaticMesh* Static=Mesh(Value.CookedPath);
        if (!Static) return false;
        const FBox Bounds=Static->GetBoundingBox();
        if (!Bounds.GetSize().Equals(Value.SourceSize,.01)) return false;
        Geometry->ClearAllMeshSections();
        Asset->SetStaticMesh(Static);
        Asset->SetRelativeTransform(FTransform(Rotation,ToEvent.RotateVector(Offset)-Rotation.RotateVector(Bounds.GetCenter()*Scale),FVector(Scale)));
    }
    else
    {
        TArray<uint8> Bytes;
        FBox Bounds(ForceInit);
        if (!Decode(Value,Bytes,Bounds)) return false;
        const FVector Center=Bounds.GetCenter();
        // Reuse a bounded palette of material sections, including SketchUp face colors.
        TArray<FProcMeshSection> Sections;
        TArray<FColor> Colors;
        TMap<uint32,int32> Palette;
        constexpr int32 MaxColors=32;
        for (int32 I=0; I<Value.Triangles; ++I)
        {
            FTriangle Face;
            FMemory::Memcpy(&Face,Bytes.GetData()+HeaderBytes+FaceBytes*I,FaceBytes);
            FVector P[3];
            for (int32 J=0; J<3; ++J)
            {
                P[J]=Orient(Value,FVector(Face.P[J])-Center)*Scale+Offset;
            }
            const FVector Normal=FVector::CrossProduct(P[2]-P[0],P[1]-P[0]).GetSafeNormal();
            if (Normal.IsNearlyZero()) continue;
            const FColor Color(Face.R,Face.G,Face.B);
            const uint32 Code=Color.ToPackedARGB();
            int32 Index=INDEX_NONE;
            if (const int32* Found=Palette.Find(Code)) Index=*Found;
            else if (Colors.Num()<MaxColors)
            {
                Index=Colors.Add(Color);
                Palette.Add(Code,Index);
                Sections.Emplace();
            }
            else
            {
                int32 Best=MAX_int32;
                for (int32 C=0; C<Colors.Num(); ++C)
                {
                    int32 Delta=FMath::Square(int32(Colors[C].R)-Face.R)+FMath::Square(int32(Colors[C].G)-Face.G)+
                        FMath::Square(int32(Colors[C].B)-Face.B);
                    if (Delta<Best) {Best=Delta;Index=C;}
                }
                if (Palette.Num()<4096) Palette.Add(Code,Index);
            }
            auto& Section=Sections[Index];
            const FProcMeshTangent Tangent((P[1]-P[0]).GetSafeNormal(),false);
            for (const auto& Position:P)
            {
                FProcMeshVertex Vertex;
                Vertex.Position=Position;
                Vertex.Normal=Normal;
                Vertex.Tangent=Tangent;
                Vertex.Color=Color;
                Section.SectionLocalBox+=Position;
                Section.ProcIndexBuffer.Add(Section.ProcVertexBuffer.Add(Vertex));
            }
        }
        if (Sections.IsEmpty()) return false;
        UMaterialInterface* Surface=LoadObject<UMaterialInterface>(nullptr,TEXT("/Game/TSAV/Materials/M_TSAVScenery.M_TSAVScenery"));
        Asset->SetStaticMesh(nullptr);
        Geometry->ClearAllMeshSections();
        Geometry->SetRelativeRotation(ToEvent);
        // Only cook collisions once. Enabling every section during insertion recooks
        // all previously inserted triangles for each successive material.
        for (int32 I=0; I<Sections.Num(); ++I)
        {
            if (I==Sections.Num()-1)
            {
                for (int32 J=0; J<I; ++J) Geometry->GetProcMeshSection(J)->bEnableCollision=true;
                Sections[I].bEnableCollision=true;
            }
            Geometry->SetProcMeshSection(I,Sections[I]);
            Sections[I].Reset();
            if (Surface)
            {
                if (auto* MID=Geometry->CreateDynamicMaterialInstance(I,Surface))
                {
                    MID->SetVectorParameterValue(TEXT("Color"),FLinearColor::FromSRGBColor(Colors[I]));
                    MID->SetScalarParameterValue(TEXT("Fill"),.14f);
                }
            }
        }
    }
    Spec=Value;
    auto* Meta=UTSAVSceneObjectComponent::EnsureForActor(this);
    Meta->ObjectType=Spec.bStage?ETSAVObjectType::Stage:ETSAVObjectType::Venue;
    return true;
}

FString ATSAVModel::CaptureTSAVState() const
{
    FString Json;
    FJsonObjectConverter::UStructToJsonObjectString(Spec,Json);
    return Json;
}

bool ATSAVModel::RestoreTSAVState(const FString& State)
{
    FTSAVModelSpec Value;
    return FTSAVModelSpec::FromJson(State,Value) && Configure(Value);
}
