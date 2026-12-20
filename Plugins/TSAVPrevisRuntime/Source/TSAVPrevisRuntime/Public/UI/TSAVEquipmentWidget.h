// Copyright TSAV. All Rights Reserved.
#pragma once
#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "TSAVEquipmentWidget.generated.h"

UCLASS()
class UTSAVEquipmentWidget final : public UUserWidget
{
    GENERATED_BODY()
public:
    bool bProjection = false;
    TWeakObjectPtr<AActor> Editing;
    FVector Placement = FVector::ZeroVector;
protected:
    virtual TSharedRef<SWidget> RebuildWidget() override;
    virtual void ReleaseSlateResources(bool bReleaseChildren) override;
private:
    friend struct FTSAVEquipmentReview;
    TMap<FString,TSharedPtr<class SEditableTextBox>> Inputs;
    // Keep distances in scene units through repeated unit changes.
    TMap<FString,double> LengthsCm;
    TArray<TSharedPtr<class SEditableTextBox>> JointFields;
    TArray<TSharedPtr<class STextBlock>> JointPitch;
    TArray<bool> JointOverrides;
    int32 VisibleJoints=0;
    FDelegateHandle UnitsHandle;
    TSharedPtr<class SScrollBox> Library;
    TSharedPtr<class STextBlock> Result;
    FString ModelId;
    bool bFlown=false,bRear=false,bRatio=false,bGuide=true,bLegs=true,bUpdating=false;
    bool bTwoMotors=false,bSideways=false;
    void RefreshList(const FString& Filter);
    void Units();
    void SetLength(const FString& Key,double Cm);
    void SetUniform(bool bReplaceCustom);
    TSharedRef<SWidget> BuildJoints(const class ATSAVAudioActor* Audio);
    bool Update(bool bApply);
    FString Read(const FString& Key) const;
    void Put(const FString& Key,double Value);
};
