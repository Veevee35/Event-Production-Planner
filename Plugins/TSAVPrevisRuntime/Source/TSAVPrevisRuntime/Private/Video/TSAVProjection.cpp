// Copyright TSAV. All Rights Reserved.
#include "Video/TSAVProjection.h"
#include "Components/StaticMeshComponent.h"
#include "JsonObjectConverter.h"
#include "Scene/TSAVScenerySurface.h"
#include "Engine/StaticMesh.h"
#include "UObject/ConstructorHelpers.h"

bool FTSAVProjectionSpec::Valid() const
{
    return Width>=30 && Width<=10000 && Height>=20 && Height<=6000 && Distance>=10 && Distance<=50000
        && FMath::Abs(Side)<=10000 && FMath::Abs(Rise)<=10000 && Projector.Len()<=96;
}

ATSAVProjection::ATSAVProjection()
{
    bUseCanvasMapping=false;
    SubpixelLayout=ETSAVLEDSubpixelLayout::None;
    EmissiveStrength=1.2f;
    static ConstructorHelpers::FObjectFinder<UStaticMesh> Round(TEXT("/Engine/BasicShapes/Cylinder.Cylinder"));
    for(int32 I=0;I<37;++I)
    {
        auto* Part=CreateGeometryComponent(*FString::Printf(TEXT("ScreenPart%d"),I),I<10);
        if(I==7 || I==8) Part->SetStaticMesh(Round.Object);
        Parts.Add(Part);
    }
}

FIntPoint ATSAVProjection::GetNativePixelResolution() const
{
    return FIntPoint(1920, FMath::Clamp(FMath::RoundToInt(1920.f*Spec.Height/FMath::Max(1.f,Spec.Width)),1,16384));
}

void ATSAVProjection::OnDisplayMaterialUpdated(UMaterialInterface* Material)
{
    Super::OnDisplayMaterialUpdated(Material);
    // An idle projection surface should remain visible under house lighting.
    if(!MediaSource && !bUseVideoSwitcher && DisplaySurface)
        TSAVScenery::Tint(DisplaySurface,FColor(226,229,232),.85f);
}

void ATSAVProjection::OnConstruction(const FTransform& Transform)
{
    Super::OnConstruction(Transform);
    Configure(Spec);
}

bool ATSAVProjection::Configure(const FTSAVProjectionSpec& Value)
{
    if(!Value.Valid() || Parts.Num()!=37) return false;
    Spec=Value;
    Spec.Media.Empty();
    const double W=Spec.Width,H=Spec.Height;
    DisplaySurface->SetRelativeLocation(FVector::ZeroVector);
    DisplaySurface->SetRelativeScale3D(FVector(.004,W*.01,H*.01));
    for(UStaticMeshComponent* Part:Parts){Part->SetVisibility(false); Part->SetCollisionEnabled(ECollisionEnabled::NoCollision);}
    const FColor Black(16,21,28),Dark(42,51,58),Alloy(112,132,145),Blue(93,215,230);
    auto Box=[&](int32 I,const FVector& P,const FVector& Size,FColor Color,FRotator Rot=FRotator::ZeroRotator)
    {
        auto* Part=Parts[I].Get();
        Part->SetRelativeLocationAndRotation(P,Rot);
        Part->SetRelativeScale3D(Size*.01);
        Part->SetVisibility(true);
        if(I<=6) Part->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
        TSAVScenery::Tint(Part,Color,I==8?.85f:I>=33?2.0f:.22f);
    };
    const double Floor=-GetActorLocation().Z/FMath::Max(.01, FMath::Abs(GetActorScale3D().Z));
    for(int32 I=0;I<2;++I)
    {
        const double S=I?1:-1;
        Box(I,FVector(0,0,S*(H*.5+5)),FVector(5,W+20,10),Black);
        Box(2+I,FVector(0,S*(W*.5+5),0),FVector(5,10,H),Black);
        const double Y=S*(W*.5+3);
        if(Spec.bLegs && Floor<-H*.5-12)
        {
            Box(4+I,FVector(2,Y,(Floor-H*.5)*.5),FVector(5,5,-H*.5-Floor),Alloy);
            Box(9+I,FVector(2,Y,Floor+2),FVector(114,5,4),Alloy);
            for(int32 J=0;J<2;J++)
            {
                const FVector A(2,Y,Floor+38),B(J?50:-46,Y,Floor+3);
                Box(11+2*I+J,(A+B)*.5,FVector((A-B).Size(),2,2),Alloy,(B-A).Rotation());
            }
        }
    }
    const FVector Lens=Spec.Lens();
    const FRotator Aim=(-Lens).Rotation();
    auto At=[&](FVector P){return Lens+Aim.RotateVector(P);};
    Box(6,At(FVector(-37,0,0)),FVector(58,61,23),Dark,Aim);
    const FRotator Cylinder=FRotationMatrix::MakeFromZ(Aim.Vector()).Rotator();
    Box(7,At(FVector(-6,0,0)),FVector(17,17,11),Black,Cylinder);
    Box(8,Lens,FVector(13,13,1),Blue,Cylinder);
    for(int I=0;I<14;I++) Box(15+I,At(FVector(-14-I*3.5,0,11.7)),FVector(1.7,38,.6),Black,Aim);
    for(int I=0;I<4;I++) Box(29+I,At(FVector((I&1)?-58:-13,(I&2)?23:-23,-12)),FVector(5,5,3),Black,Aim);
    if(Spec.bGuide) for(int I=0;I<4;I++)
    {
        FVector C(0,(I&1)?W*.5:-W*.5,(I&2)?H*.5:-H*.5);
        Box(33+I,(C+Lens)*.5,FVector((C-Lens).Size(),.9,.9),Blue,(C-Lens).Rotation());
    }
    return true;
}

FString ATSAVProjection::CaptureTSAVState() const
{
    FTSAVProjectionSpec Saved=Spec;
    Saved.Media=Super::CaptureTSAVState();
    FString Json;
    FJsonObjectConverter::UStructToJsonObjectString(Saved,Json);
    return Json;
}
bool ATSAVProjection::RestoreTSAVState(const FString& State)
{
    FTSAVProjectionSpec Next;
    return FJsonObjectConverter::JsonObjectStringToUStruct(State,&Next) && Next.Valid()
        && Super::RestoreTSAVState(Next.Media) && Configure(Next);
}
