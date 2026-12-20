// Copyright TSAV. All Rights Reserved.
#include "Drape/TSAVDrape.h"
#include "Core/TSAVUnits.h"

#include "Components/BoxComponent.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Dom/JsonObject.h"
#include "Engine/StaticMesh.h"
#include "Interaction/TSAVSceneObjectComponent.h"
#include "JsonObjectConverter.h"
#include "ProceduralMeshComponent.h"
#include "Scene/TSAVScenerySurface.h"
#include "Serialization/JsonSerializer.h"
#include "UObject/ConstructorHelpers.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(TSAVDrape)

namespace TSAVDrapery
{
    // Sewn header, variable gathering and a weighted hem. Reverse the triangles
    // and normals on the back so the same scenery material works from backstage.
    static FProcMeshSection Cloth(const FTSAVDrapeSpec& S,float Header)
    {
        const double Bottom=S.Bottom()+.3;
        const double Drop=Header-Bottom;
        const int32 Folds=FMath::Clamp(FMath::RoundToInt(S.Width/18.f),2,864);
        constexpr int32 Samples=10;
        const int32 Steps=Folds*Samples;
        const double Heights[]={0,.006,.024,.135,.28,.46,.63,.78,.9,.956,.971,.99,1};
        constexpr int32 Rows=UE_ARRAY_COUNT(Heights);
        const int32 RowSize=Steps+1;
        const int32 SideSize=Rows*RowSize;
        FProcMeshSection Out;
        auto& Points=Out.ProcVertexBuffer;
        auto& Indices=Out.ProcIndexBuffer;
        Points.SetNum(2*SideSize);
        Indices.Reserve(12*Steps*(Rows-1));
        for(int32 J=0;J<Rows;++J)
        {
            const double T=Heights[J];
            const double Gather=FMath::Clamp((1.-T)/.05,0.,1.);
            const double Hem=J==0?-.6:J==1?-1.3:J==10?-.8:0.;
            for(int32 I=0;I<=Steps;++I)
            {
                const double Fraction=double(I)/Steps;
                const double Phase=UE_TWO_PI*I/Samples;
                // The top is pulled almost flat over the pipe. Lower folds drift
                // slightly so the drape doesn't read as corrugated metal.
                const double Shift=(.36*FMath::Sin(.203*Phase)+.24*FMath::Sin(.119*Phase))*(1.-T);
                const double Wave=FMath::Sin(Phase+Shift)+.17*FMath::Sin(2*Phase+.5+2*Shift);
                const double Body=.9+.14*FMath::Sin(.167*Phase)*FMath::Sin(T*UE_PI);
                const double X=Hem-1.4+(1.-Gather)*(-1.6)+Gather*(4.25*Body*Wave+.42*FMath::Cos(Phase*.027));
                const double Y=(Fraction-.5)*S.Width;
                const double Z=Bottom+T*Drop+(1.-T)*.22*(1.+FMath::Cos(.47*Phase));
                FProcMeshVertex& V=Points[J*RowSize+I];
                V.Position=FVector(X,Y,Z);
                V.UV0=FVector2D(Fraction,1.-T);
                V.Color=FColor::White;
                Out.SectionLocalBox+=V.Position;
            }
        }
        for(int32 J=0;J<Rows;++J)
            for(int32 I=0;I<=Steps;++I)
            {
                const int32 Index=J*RowSize+I;
                const FVector Along=Points[Index+(I<Steps?1:0)].Position-Points[Index-(I>0?1:0)].Position;
                const FVector Up=Points[Index+(J<Rows-1?RowSize:0)].Position-Points[Index-(J>0?RowSize:0)].Position;
                auto& V=Points[Index];
                V.Normal=FVector::CrossProduct(Up,Along).GetSafeNormal();
                V.Tangent=FProcMeshTangent(Along.GetSafeNormal(),false);
                auto& Back=Points[Index+SideSize];
                Back=V;
                Back.Normal=-V.Normal;
                Back.Position.X+=.06;
                if(I==Steps || J==Rows-1)continue;
                const uint32 A=Index,B=Index+1,C=B+RowSize,D=A+RowSize,Offset=SideSize;
                Indices.Append({A,B,C,A,C,D,C+Offset,B+Offset,A+Offset,D+Offset,C+Offset,A+Offset});
            }
        return Out;
    }
}

FTSAVDrapeSpec::FTSAVDrapeSpec()
{
    HeaderRig.bBlack=true;
    for(const auto& Hoist:FTSAVF34Catalog::Motors())
        if(FCString::Strcmp(Hoist.Model,TEXT("GIS LP500/1NL.D8+"))==0)
        {
            HeaderRig.Motor=Hoist.Model;
            HeaderRig.WLLKg=Hoist.WLLKg;
            HeaderRig.BodyKg=Hoist.BodyKg;
            HeaderRig.ChainKgPerM=Hoist.ChainKgPerM;
            break;
        }
}

void FTSAVDrapeSpec::FitHeaderMotors(float StageWidthCm)
{
    if (!bFlown || !bAutoMotorSpacing) return;
    const float FitWidth=Width==0.f ? FMath::Max(75.f,StageWidthCm) : HeaderWidthCm();
    const double Span=ATSAVF34Rig::SizeCm(HeaderRig,FitWidth).Y;
    if (Span<=0.) return;
    // Preserve the old 10% inset on short runs. Use the fewest equal bays
    // that fit, with 0.2 mm of rounding allowance for float pick fractions.
    constexpr double EndLimit=8.*30.48-.02, PitchLimit=40.*30.48-.02;
    const int32 BaysNeeded=FMath::Max(1,FMath::CeilToInt((Span-2.*EndLimit)/PitchLimit));
    const double Inset=FMath::Clamp(Span*.1,(Span-BaysNeeded*PitchLimit)*.5,EndLimit);
    HeaderRig.Picks=BaysNeeded+1;
    HeaderRig.EndInsetPercent=float(100.*Inset/Span);
}

bool FTSAVDrapeSpec::Validate(FString& Error) const
{
    Error.Reset();
    if(Version!=3)Error=TEXT("This drape uses an unsupported version.");
    else if(!FMath::IsFinite(Width)||Width<30.f||Width>100000.f)Error=FString::Printf(TEXT("Enter a drape width from %s to %s."),*TSAVUnits::Length(30),*TSAVUnits::Length(100000));
    else if(!FMath::IsFinite(Height)||Height<30.f||Height>3000.f)Error=FString::Printf(TEXT("Enter a drape height from %s to %s."),*TSAVUnits::Length(30),*TSAVUnits::Length(3000));
    else if(!FMath::IsFinite(Clearance)||Clearance<0||Clearance>3000.f)Error=FString::Printf(TEXT("Enter the lower edge from %s to %s above the floor."),*TSAVUnits::Length(0),*TSAVUnits::Length(3000));
    else if(!FMath::IsFinite(MaxSpan)||MaxSpan<60.f||MaxSpan>1000.f)Error=FString::Printf(TEXT("Enter a bay width from %s to %s."),*TSAVUnits::Length(60),*TSAVUnits::Length(1000));
    else if(HeaderRig.SKU!=TEXT("AUTO") || HeaderRig.Motor==TEXT("None"))
        Error=TEXT("A flown drape needs a straight auto-fit F34 header and a motor selection.");
    else if(!ATSAVF34Rig::Validate(HeaderRig,HeaderWidthCm(),Error))return false;
    return Error.IsEmpty();
}

int32 FTSAVDrapeSpec::Bays() const
{
    return FMath::Max(1,FMath::CeilToInt(Width/MaxSpan-.00001f));
}

FString FTSAVDrapeSpec::ColorName() const
{
    return TEXT("#")+Color.ToHex().Left(6);
}

ATSAVDrape::ATSAVDrape()
{
    PrimaryActorTick.bCanEverTick=false;
    SetRootComponent(CreateDefaultSubobject<USceneComponent>(TEXT("Root")));
    auto* Meta=CreateDefaultSubobject<UTSAVSceneObjectComponent>(TEXT("Scene identity"));
    Meta->ObjectType=ETSAVObjectType::Scenic;
    Meta->DisplayName=FText::FromString(TEXT("Pipe and drape"));
    Fabric=CreateDefaultSubobject<UProceduralMeshComponent>(TEXT("Pleated fabric"));
    Fabric->SetupAttachment(RootComponent);
    Fabric->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    Fabric->SetCanEverAffectNavigation(false);
    Fabric->SetCastShadow(true);
    SelectionBounds=CreateDefaultSubobject<UBoxComponent>(TEXT("Drape pick surface"));
    SelectionBounds->SetupAttachment(RootComponent);
    SelectionBounds->SetCollisionProfileName(TEXT("BlockAll"));
    SelectionBounds->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
    SelectionBounds->SetCanEverAffectNavigation(false);

    static ConstructorHelpers::FObjectFinder<UStaticMesh> Tube(TEXT("/Engine/BasicShapes/Cylinder.Cylinder"));
    static ConstructorHelpers::FObjectFinder<UStaticMesh> Cube(TEXT("/Engine/BasicShapes/Cube.Cube"));
    Rails=CreateDefaultSubobject<UInstancedStaticMeshComponent>(TEXT("Crossbars"));
    Posts=CreateDefaultSubobject<UInstancedStaticMeshComponent>(TEXT("Uprights"));
    Bases=CreateDefaultSubobject<UInstancedStaticMeshComponent>(TEXT("Floor plates"));
    Fittings=CreateDefaultSubobject<UInstancedStaticMeshComponent>(TEXT("Clamps"));
    HangingLoops=CreateDefaultSubobject<UInstancedStaticMeshComponent>(TEXT("Suspension marks"));
    HeaderAssembly.Create(*this);
    for(auto* Mesh:{Rails.Get(),Posts.Get(),Bases.Get(),Fittings.Get(),HangingLoops.Get()})
    {
        Mesh->SetupAttachment(RootComponent);
        Mesh->SetMobility(EComponentMobility::Movable);
        const bool bBox=Mesh==Bases.Get()||Mesh==HangingLoops.Get();
        Mesh->SetStaticMesh(bBox?Cube.Object:Tube.Object);
        Mesh->SetCanEverAffectNavigation(false);
        Mesh->SetCollisionProfileName(TEXT("BlockAll"));
        Mesh->SetCollisionEnabled(Mesh==Fittings.Get()?ECollisionEnabled::NoCollision:ECollisionEnabled::QueryOnly);
        Mesh->SetCastShadow(true);
    }
}

bool ATSAVDrape::Configure(const FTSAVDrapeSpec& Value)
{
    FString Error;
    if(!Value.Validate(Error))return false;
    for(auto* Component:{Rails.Get(),Posts.Get(),Bases.Get(),Fittings.Get(),HangingLoops.Get()})
        if(!Component || !Component->GetStaticMesh())return false;
    const int32 N=Value.Bays();
    const double Spacing=Value.Width/N;
    const float H=Value.Top();
    const float RailZ=H-(Value.bFlown?13.f:4.f);
    const float Header=RailZ+(Value.bFlown?-2.5f:1.5f);
    FProcMeshSection Panel=TSAVDrapery::Cloth(Value,Header);

    TArray<FTransform> Bar,Uprights,Plates,Clips,Ties;
    const FQuat Across=FQuat::FindBetweenNormals(FVector::UpVector,FVector::RightVector);
    auto Part=[](TArray<FTransform>& Group,FVector Center,FVector Size,FQuat Rotation=FQuat::Identity)
    {
        Group.Emplace(Rotation,Center,Size*.01);
    };
    for(int32 I=0;I<=N;++I)
    {
        const double Y=I*Spacing-Value.Width*.5;
        if(I<N)
        {
            Part(Bar,FVector(0,Y+Spacing*.5,RailZ),FVector(4.8,4.8,Spacing),Across);
            Part(Clips,FVector(0,Y+Spacing*.52,RailZ),FVector(5.3,5.3,8),Across);
        }
        if(Value.bFlown)
        {
            Part(Clips,FVector(0,Y,RailZ),FVector(6.4,6.4,5.4),Across);
            for(int Sign:{-1,1})Part(Ties,FVector(Sign*2.3,Y,H-6.5),FVector(.9,3.6,13));
            Part(Ties,FVector(0,Y,H-.5),FVector(5.6,3.6,1));
        }
        else
        {
            Part(Plates,FVector(0,Y,.52),FVector(60,FMath::Min(46.,Spacing-.2),1.04));
            Part(Uprights,FVector(6.8,Y,H*.275),FVector(5.1,5.1,H*.55));
            Part(Uprights,FVector(6.8,Y,H*.775),FVector(4.45,4.45,H*.45));
            Part(Clips,FVector(6.8,Y,H*.55),FVector(6.1,6.1,5.8));
            Part(Clips,FVector(6.8,Y,3.8),FVector(6.9,6.9,6.4));
            Part(Clips,FVector(3.3,Y,RailZ),FVector(5.8,5.8,9.8),FQuat::FindBetweenNormals(FVector::UpVector,FVector::ForwardVector));
        }
    }
#if WITH_EDITOR
    Modify();
#endif
    FTSAVDrapeSpec Fitted=Value;
    Fitted.FitHeaderMotors();
    if(Value.bFlown)
    {
        if(!HeaderAssembly.Configure(Fitted.HeaderRig,Value.HeaderWidthCm(),Value.HeaderCenter()))return false;
    }
    else HeaderAssembly.Clear();
    Spec=Fitted;
    Spec.HeaderRig.TargetM=Value.HeaderWidthCm()*.01f;
    Fabric->SetProcMeshSection(0,Panel);
    TSAVScenery::Tint(Fabric,Value.Color,.58f);
    SelectionBounds->SetRelativeLocation(FVector(-1,0,Value.Bottom()+Value.Height*.5f));
    SelectionBounds->SetBoxExtent(FVector(7,Value.Width*.5f,Value.Height*.5f));
    auto Install=[](UInstancedStaticMeshComponent* Component,const TArray<FTransform>& Group,FColor Color)
    {
        Component->ClearInstances();
        if(Group.IsEmpty())return;
        TSAVScenery::Tint(Component,Color,1.6f);
        Component->AddInstances(Group,false,false,false);
    };
    Install(Rails,Bar,FColor(104,111,121));
    Install(Posts,Uprights,FColor(114,119,128));
    Install(Bases,Plates,FColor(51,57,63));
    Install(Fittings,Clips,FColor(66,70,76));
    Install(HangingLoops,Ties,FColor(52,55,60));
    return true;
}

void ATSAVDrape::GetMotorPositions(TArray<FVector>& OutWorldCm) const
{
    if(!Spec.bFlown){OutWorldCm.Reset();return;}
    FTSAVF34Assembly::MotorPositions(Spec.HeaderRig,FTransform(Spec.HeaderCenter())*GetActorTransform(),OutWorldCm);
}

void ATSAVDrape::AppendPlannerDevices(TArray<TSharedPtr<FJsonValue>>& Devices,const FString& Id,const FString& Title) const
{
    const int32 Count=Spec.Bays();
    const float BayWidth=Spec.Width/Count;
    const FVector Location=GetActorLocation();
    auto Add=[&](const FString& Suffix,const FString& Key,const FString& Model,int32 Qty)
    {
        auto D=MakeShared<FJsonObject>();
        D->SetStringField(TEXT("id"),Id+Suffix);
        D->SetStringField(TEXT("category"),TEXT("Drape"));
        D->SetStringField(TEXT("name"),Suffix.IsEmpty()?Title:Title+TEXT(" / ")+Model);
        D->SetStringField(TEXT("key"),Key);
        D->SetStringField(TEXT("model"),Model);
        D->SetNumberField(TEXT("qty"),Qty);
        D->SetBoolField(TEXT("powered"),false);
        D->SetNumberField(TEXT("x"),Location.X*.01);
        D->SetNumberField(TEXT("y"),Location.Y*.01);
        D->SetNumberField(TEXT("z"),Location.Z*.01);
        D->SetNumberField(TEXT("yaw"),GetActorRotation().Yaw);
        if(!Suffix.IsEmpty())
        {
            D->SetBoolField(TEXT("part"),true);
            D->SetStringField(TEXT("parentId"),Id);
        }
        Devices.Add(MakeShared<FJsonValueObject>(D));
        return D;
    };
    auto Parent=Add(TEXT(""),TEXT("drape:assembly"),TEXT("Pipe and drape"),0);
    Parent->SetBoolField(TEXT("drape"),true);
    Parent->SetBoolField(TEXT("flown"),Spec.bFlown);
    const FVector Scale=GetActorScale3D().GetAbs();
    Parent->SetNumberField(TEXT("width"),Spec.Width*Scale.Y*.01);
    Parent->SetNumberField(TEXT("depth"),(Spec.bFlown?.36:.6)*Scale.X);
    Parent->SetNumberField(TEXT("height"),Spec.Height*Scale.Z*.01);
    Parent->SetNumberField(TEXT("z"),GetActorTransform().TransformPosition(FVector(0,0,Spec.Top())).Z*.01);
    if(!Scale.Equals(FVector::OneVector,.001))Parent->SetStringField(TEXT("review"),TEXT("Drape is scaled. Reset scale and edit drape size for matching inventory."));
    const FString Color=Spec.ColorName();
    Add(TEXT("/cloth"),FString::Printf(TEXT("drape:%.1fx%.1f:%s"),BayWidth,Spec.Height,*Color),
        FString::Printf(TEXT("Drape %s / %s wide x %s high"),*Color,*TSAVUnits::Length(BayWidth,3),*TSAVUnits::Length(Spec.Height,3)),Count);
    Add(TEXT("/rail"),FString::Printf(TEXT("drape:bar:%.1f"),Spec.MaxSpan),
        FString::Printf(TEXT("Adjustable crossbar up to %s"),*TSAVUnits::Length(Spec.MaxSpan,3)),Count);
    if(Spec.bFlown)
    {
        Add(TEXT("/ties"),TEXT("drape:pick"),TEXT("Drape bar suspension kit / verify hardware"),Count+1);
        const FTransform HeaderWorld=FTransform(Spec.HeaderCenter())*GetActorTransform();
        FTSAVF34Assembly::AppendPlannerDevices(Devices,Id,Title,Spec.HeaderRig,HeaderWorld,Parent);
        if(Parent->HasField(TEXT("rig")))
        {
            const auto& Rig=Parent->GetObjectField(TEXT("rig"));
            Parent->SetNumberField(TEXT("headerM"),Rig->GetNumberField(TEXT("length")));
            Parent->SetNumberField(TEXT("headerTrimM"),HeaderWorld.GetLocation().Z*.01);
            Parent->SetArrayField(TEXT("supportPoints"),Rig->GetArrayField(TEXT("picks")));
        }
    }
    else
    {
        Add(TEXT("/upright"),FString::Printf(TEXT("drape:post:%.1f"),Spec.Height),
            FString::Printf(TEXT("Pipe upright %s"),*TSAVUnits::Length(Spec.Height,3)),Count+1);
        Add(TEXT("/base"),TEXT("drape:base"),TEXT("Pipe base and pin"),Count+1);
    }
}

FString ATSAVDrape::CaptureTSAVState() const
{
    FString Json;
    FJsonObjectConverter::UStructToJsonObjectString(Spec,Json);
    return Json;
}

bool ATSAVDrape::RestoreTSAVState(const FString& State)
{
    FTSAVDrapeSpec Restored;
    TSharedPtr<FJsonObject> Object;
    if(State.Len()<=2 || !FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(State),Object) || !Object)return false;
    int32 Version=0;
    if(!Object->TryGetNumberField(TEXT("version"),Version))return false;
    if(Version==1)
    {
        // Original projects stored the cloth and bars only. Preserve strict
        // validation of those fields while supplying the new support defaults.
        Object->SetObjectField(TEXT("headerRig"),FJsonObjectConverter::UStructToJsonObject(Restored.HeaderRig));
    }
    if(Version==1 || Version==2)
    {
        // A v2 file explicitly stored its motor layout. Keep those picks
        // until the user switches that drape to automatic spacing.
        Object->SetNumberField(TEXT("version"),3);
        Object->SetBoolField(TEXT("bAutoMotorSpacing"),Version==1);
    }
    return FJsonObjectConverter::JsonObjectToUStruct(Object.ToSharedRef(),&Restored,0,0,true) && Configure(Restored);
}

#if WITH_EDITOR
void ATSAVDrape::PostEditUndo()
{
    Super::PostEditUndo();
    if(IsValid(this))Configure(Spec);
}
#endif
