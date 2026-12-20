// Copyright TSAV. All Rights Reserved.
#pragma once
#include "CoreMinimal.h"
#include "Audio/TSAVAudio.h"
#include "Interaction/TSAVSceneObjectComponent.h"
#include "Scene/TSAVEventBuilder.h"
#include "Scene/TSAVBackdropWall.h"
#include "Dom/JsonObject.h"

namespace TSAVWire
{
    using Obj=TSharedPtr<FJsonObject>;
    using Values=TArray<TSharedPtr<FJsonValue>>;
    inline FString Id(){return FGuid::NewGuid().ToString(EGuidFormats::Digits);}
    inline FString Key(AActor* A)
    {
        auto* Tag=IsValid(A)?A->FindComponentByClass<UTSAVSceneObjectComponent>():nullptr;
        return Tag && Tag->ObjectId.IsValid()?Tag->ObjectId.ToString():FString();
    }
    inline FString Text(const Obj& O,const TCHAR* K){FString S;if(O)O->TryGetStringField(K,S);return S;}
    inline double Number(const Obj& O,const TCHAR* K,double F=0)
    {
        double V;
        return O && O->TryGetNumberField(K,V) && FMath::IsFinite(V)?FMath::Clamp(V,-100000.,100000.):F;
    }
    inline bool Yes(const Obj& O,const TCHAR* K){bool V=false;return O&&O->TryGetBoolField(K,V)&&V;}
    inline Obj Child(const Obj& O,const TCHAR* K)
    {
        const Obj* P=nullptr;
        return O && O->TryGetObjectField(K,P)?*P:nullptr;
    }
    inline Obj Ensure(const Obj& O,const TCHAR* K)
    {
        Obj Sub=Child(O,K);
        if(!Sub){Sub=MakeShared<FJsonObject>();O->SetObjectField(K,Sub);}
        return Sub;
    }
    inline const Values& List(const Obj& O,const TCHAR* K)
    {
        static const Values Empty;
        const Values* V=nullptr;
        return O && O->TryGetArrayField(K,V)?*V:Empty;
    }
    inline Obj AsObj(const TSharedPtr<FJsonValue>& V)
    {
        const Obj* P=nullptr;
        return V && V->TryGetObject(P)?*P:nullptr;
    }
    inline TSharedPtr<FJsonValue> Wrap(const Obj& O){return MakeShared<FJsonValueObject>(O);}
    inline Obj Pt(FVector P)
    {
        Obj O=MakeShared<FJsonObject>();O->SetNumberField(TEXT("x"),P.X*.01);O->SetNumberField(TEXT("y"),P.Y*.01);O->SetNumberField(TEXT("z"),P.Z*.01);return O;
    }
    inline FVector ReadPt(const Obj& O,double H=0){return FVector(Number(O,TEXT("x")),Number(O,TEXT("y")),Number(O,TEXT("z"),H))*100.;}
    inline FVector ReadBend(const Obj& Bend,double Height,const Obj& From,const Obj& To,const FVector& Start,const FVector& End)
    {
        FVector P=ReadPt(Bend,Height);
        const FString Device=Text(Bend,TEXT("follow"));
        if(Device.IsEmpty())return P;
        const FVector* Anchor=Device==Text(From,TEXT("id"))?&Start:Device==Text(To,TEXT("id"))?&End:nullptr;
        if(!Anchor)return P;
        // Each specified axis is relative to the socket, in world axes.
        if(Bend->HasField(TEXT("dx")))P.X=Anchor->X+Number(Bend,TEXT("dx"))*100.;
        if(Bend->HasField(TEXT("dy")))P.Y=Anchor->Y+Number(Bend,TEXT("dy"))*100.;
        if(Bend->HasField(TEXT("dz")))P.Z=Anchor->Z+Number(Bend,TEXT("dz"))*100.;
        return P;
    }
    inline FVector Origin(AActor* A)
    {
        FVector P=A->GetActorLocation();
        if(auto* Set=Cast<ATSAVEventScenery>(A);Set && Set->GetSettings().Kind==ETSAVEventPiece::ControlDesk)
            P.Z+=Set->GetFOHHeightCm()*FMath::Abs(A->GetActorScale3D().Z);
        return P;
    }
    inline FRotator Heading(AActor* A){return FRotator(0,A->GetActorRotation().Yaw,0);}
    inline void SetOffset(const Obj& O,const FVector& V)
    {
        O->SetNumberField(TEXT("dx"),V.X*.01);O->SetNumberField(TEXT("dy"),V.Y*.01);O->SetNumberField(TEXT("dz"),V.Z*.01);
    }
    inline FVector Offset(const Obj& O){return FVector(Number(O,TEXT("dx")),Number(O,TEXT("dy")),Number(O,TEXT("dz")))*100.;}
    inline FString Safe(const FString& S){return S.TrimStartAndEnd().Left(80);}
    inline void MotorPoints(AActor* Actor,TArray<FVector>& Points)
    {
        if(auto* Rig=Cast<ATSAVF34Rig>(Actor))
            FTSAVF34Assembly::MotorPositions(Rig->GetSettings(),Rig->GetActorTransform(),Points);
        else if(auto* Drape=Cast<ATSAVDrape>(Actor))Drape->GetMotorPositions(Points);
        else if(auto* Hang=Cast<ATSAVAudioActor>(Actor))Hang->GetMotorPositions(Points);
        else if(auto* Backdrop=Cast<ATSAVBackdropWall>(Actor))Backdrop->GetMotorPositions(Points);
    }
}
