// Copyright TSAV. All Rights Reserved.
#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "TSAVLightConsoleWidget.generated.h"

class UTSAVLightPanel;
class ATSAVLightingShow;
class SVerticalBox;
class SEditableTextBox;

/** Standalone light selection and group programming. The room inspector can stay on another tab. */
UCLASS()
class TSAVPREVISRUNTIME_API UTSAVLightConsoleWidget final : public UUserWidget
{
	GENERATED_BODY()
public:
	TWeakObjectPtr<class UTSAVMainWidget> LightingHost;
	const TArray<TWeakObjectPtr<AActor>>& SelectionForPatch() const { return Picked; }
	void CancelAim();
#if !UE_BUILD_SHIPPING
	bool CheckConsole();
#endif
protected:
	virtual TSharedRef<SWidget> RebuildWidget() override;
	virtual void NativeTick(const FGeometry& Geometry,float Delta) override;
	virtual void ReleaseSlateResources(bool bReleaseChildren) override;
private:
	using FLight=TWeakObjectPtr<AActor>;
	struct FEntry
	{
		FLight Actor;
		FGuid Id;
		FString Name,Address;
		int32 Universe=MAX_int32,Channel=0;
		bool operator==(const FEntry& Other) const = default;
	};

	UPROPERTY(Transient) TObjectPtr<UTSAVLightPanel> Controls;
	TSharedPtr<SVerticalBox> LightRows, GroupRows;
	TSharedPtr<SEditableTextBox> GroupName;
	TWeakObjectPtr<ATSAVLightingShow> LastShow;
	TArray<FEntry> Roster;
	TArray<FLight> Picked, RoomLights, BeforeRange;
	FLight FixtureAnchor;
	int32 GroupAnchor=INDEX_NONE;
	TSet<int32> RangedGroups;
	int32 ActiveGroup=INDEX_NONE, Revision=INDEX_NONE;
	bool bConfirmDelete=false;
	bool bReturnAfterAim=false;
	bool bHouseTab=false;
	bool bHouseSelected=false;
	float Elapsed=0;
	FString Search,Feedback;

	void Refresh(bool bForce=false);
	void RebuildLights();
	void RebuildGroups();
	void SetLights(TArray<FLight> Next,bool bFixtureClick=false);
	void PickHouse();
	void PickMatches(const FString& Prefix,bool bAdd=false);
	void PickFixture(FLight Light,bool bShift=false,bool bCtrl=false);
	void Recall(int32 Number,bool bAdd=false,bool bExtend=false);
	void Store(bool bUpdate);
	void RemoveGroup();
	void ForgetGroup();
	void ShowInRoom();
	void AimChanged(bool bActive);
	bool Matches(const FEntry& Entry) const;
	TSharedRef<SWidget> FixtureColumn();
	TSharedRef<SWidget> GroupColumn();
};
