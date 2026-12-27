// Copyright TSAV. All Rights Reserved.
#include "UI/TSAVLightConsoleWidget.h"
#include "UI/TSAVLightingMenu.h"
#include "UI/TSAVMainWidget.h"

#include "TSAVPrevisRuntime.h"
#include "UI/TSAVLightPanel.h"
#include "UI/TSAVHousePanel.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "Core/TSAVUnits.h"
#include "UI/TSAVDialogStyle.h"
#include "Lighting/TSAVArtNetOutput.h"
#include "Lighting/TSAVBasicLights.h"
#include "Lighting/TSAVHouseLights.h"
#include "Lighting/TSAVLightingShow.h"
#include "Interaction/TSAVSceneObjectComponent.h"
#include "Interaction/TSAVPlayerController.h"
#include "Interaction/TSAVSelectionSubsystem.h"
#include "Interaction/TSAVCommandSubsystem.h"
#include "Library/DMXEntityFixturePatch.h"
#include "Engine/LocalPlayer.h"
#include "Engine/GameInstance.h"
#include "Engine/GameViewportClient.h"
#include "EngineUtils.h"
#include "Framework/Application/SlateApplication.h"
#include "Misc/App.h"
#include "GameFramework/PlayerController.h"
#include "Styling/CoreStyle.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SEditableTextBox.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SScrollBox.h"
#include "Widgets/Layout/SWidgetSwitcher.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Text/STextBlock.h"
#include "Widgets/SWindow.h"

namespace TSAVLightDesk
{
	const FLinearColor Dark(.013f,.024f,.041f),Panel(.03f,.05f,.078f),Button(.08f,.13f,.18f),
		Active(.035f,.235f,.22f),White(.89f,.94f,1),Muted(.55f,.69f,.78f),Mint(.16f,.87f,.74f);
	static FSlateFontInfo Font(int32 Size=11,bool Bold=false){return FCoreStyle::GetDefaultFontStyle(Bold?"Bold":"Regular",Size);}
	static const FSlateBrush* Solid(){return FCoreStyle::Get().GetBrush("WhiteBrush");}
	static TSharedRef<STextBlock> Label(const FString& Value,FLinearColor Color=White,int32 Size=11,bool Bold=false)
	{
		return SNew(STextBlock).Text(FText::FromString(Value)).ColorAndOpacity(Color).Font(Font(Size,Bold)).AutoWrapText(true);
	}
	static TSharedRef<SButton> Action(const FString& Value,TFunction<void()> Run,bool Primary=false)
	{
		return SNew(SButton).ButtonStyle(TSAVDialog::ButtonStyle()).HAlign(HAlign_Center).VAlign(VAlign_Center)
			.ButtonColorAndOpacity(Primary?Mint:Button).ContentPadding(FMargin(6,8))
			.OnClicked_Lambda([Run=MoveTemp(Run)]{Run();return FReply::Handled();})
			[SNew(STextBlock).Text(FText::FromString(Value)).Font(Font(10,true)).ColorAndOpacity(Primary?Dark:White)];
	}
	static float Read(AActor* Actor,FName Channel)
	{
		if(auto* Head=Cast<ATSAVDMXFixture>(Actor))return Head->GetPreviewChannel(Channel);
		if(auto* Lamp=Cast<ATSAVBasicLight>(Actor))return Lamp->Read(Channel);
		return 0;
	}
	static void Remember(ATSAVLightingShow* Show,const FString& Before)
	{
		if(auto* GI=Show->GetGameInstance())
			if(auto* History=GI->GetSubsystem<UTSAVCommandSubsystem>())
				History->CommitAppliedActorStates({Show},{Before},FText::FromString(TEXT("Edit light group")));
	}
}

// Both desks share the show's mode. Closing or detaching a desk must never take a preview live.
TSharedRef<SWidget> TSAVLightingMenu::BlindButton(TWeakObjectPtr<UWorld> World,FSimpleDelegate OnChanged)
{
	using namespace TSAVLightDesk;
	auto Blind=[World]{const auto* S=ATSAVLightingShow::Find(World.Get());return S&&S->IsBlind();};
	return SNew(SButton).ButtonStyle(TSAVDialog::ButtonStyle()).ContentPadding(FMargin(12,8))
		.HAlign(HAlign_Center).VAlign(VAlign_Center)
		.ButtonColorAndOpacity_Lambda([Blind]{return FSlateColor(Blind()?FLinearColor(1.f,.63f,.27f):TSAVLightDesk::Button);})
		.ToolTipText_Lambda([Blind]{return FText::FromString(Blind()?
			TEXT("Exit Blind. A replaced live scene plays with its saved delay and fade. Unsaved preview changes are discarded."):
			TEXT("Hold live lighting output while you adjust lights in 3D and save scenes. Closing the console keeps Blind on."));})
		.OnClicked_Lambda([World,OnChanged]{
			if(auto* S=ATSAVLightingShow::Find(World.Get(),true))
			{
				S->SetBlind(!S->IsBlind());
				OnChanged.ExecuteIfBound();
			}
			return FReply::Handled();
		})
		[SNew(STextBlock).Font(Font(11,true))
			.ColorAndOpacity_Lambda([Blind]{return FSlateColor(Blind()?Dark:White);})
			.Text_Lambda([Blind]{return FText::FromString(Blind()?TEXT("Exit Blind"):TEXT("Blind edit"));})];
}

TSharedRef<SWidget> TSAVLightingMenu::BlindStatus(TWeakObjectPtr<UWorld> World)
{
	return SNew(STextBlock).Font(TSAVLightDesk::Font(10,true)).AutoWrapText(true)
		.Margin(FMargin(0,0,0,10)).ColorAndOpacity(FLinearColor(1.f,.63f,.27f))
		.Visibility_Lambda([World]{
			const auto* S=ATSAVLightingShow::Find(World.Get());
			return S && S->IsBlind()?EVisibility::Visible:EVisibility::Collapsed;
		})
		.Text_Lambda([World]{
			const auto* S=ATSAVLightingShow::Find(World.Get());
			if(!S||!S->IsBlind())return FText::GetEmpty();
			const int32 Live=S->GetLiveCue();
			const FString Held=Live==INDEX_NONE?TEXT("Output held"):FString::Printf(TEXT("Live scene %02d held"),Live);
			return FText::FromString(FString::Printf(TEXT("BLIND    /    %s    /    Save the 3D preview in Scenes. Replacing a live scene retriggers it on exit. Unsaved changes are discarded."),*Held));
		});
}

void UTSAVLightConsoleWidget::CancelAim()
{
	if (Controls && Controls->IsTargeting()) Controls->CancelAim();
	bReturnAfterAim=false;
}

void UTSAVLightConsoleWidget::AimChanged(bool bActive)
{
	// The fallback viewport host covers the entire room. A native tool window
	// can stay visible on a second monitor throughout the gesture.
	const bool bInRoom=IsInViewport();
	if (bInRoom) SetVisibility(bActive ? ESlateVisibility::Collapsed : ESlateVisibility::SelfHitTestInvisible);
	bReturnAfterAim=false;
	if (FApp::IsUnattended() || !FSlateApplication::IsInitialized()) return;
	auto* Viewport=GetWorld() ? GetWorld()->GetGameViewport() : nullptr;
	const auto Room=Viewport ? Viewport->GetWindow() : nullptr;
	if (!Room) return;
	if (bActive)
	{
		if (!bInRoom) Room->BringToFront(true);
		FSlateApplication::Get().SetAllUserFocusToGameViewport();
	}
	else bReturnAfterAim=!bInRoom && Room->IsActive();
}

void UTSAVLightConsoleWidget::NativeTick(const FGeometry& Geometry,float Delta)
{
	Super::NativeTick(Geometry,Delta);
	// A point aim completes on press. Wait until release before raising the
	// console so the release cannot land on a control under the cursor.
	if (bReturnAfterAim && !FSlateApplication::Get().GetPressedMouseButtons().Contains(EKeys::LeftMouseButton))
	{
		bReturnAfterAim=false;
		auto* Viewport=GetWorld() ? GetWorld()->GetGameViewport() : nullptr;
		const auto Room=Viewport ? Viewport->GetWindow() : nullptr;
		if (Room && Room->IsActive())
			if (auto Host=FSlateApplication::Get().FindWidgetWindow(TakeWidget()); Host && Host!=Room && Host->IsVisible())
				Host->BringToFront(true);
	}
	Elapsed+=Delta;
	if(Elapsed>=.25f){Elapsed=0; Refresh();}
}

void UTSAVLightConsoleWidget::ReleaseSlateResources(bool bReleaseChildren)
{
	if (Controls) Controls->OnAimChanged=nullptr;
	CancelAim();
	Super::ReleaseSlateResources(bReleaseChildren);
	LightRows.Reset();
	GroupRows.Reset();
	GroupName.Reset();
	Controls=nullptr;
}

void UTSAVLightConsoleWidget::Refresh(bool bForce)
{
	if(!GetWorld() || !Controls || !LightRows || !GroupRows)return;
	TArray<FEntry> Next;
	auto Collect=[&](AActor* Actor)
	{
		if(!UTSAVLightPanel::CanControl(Actor))return;
		const auto* Meta=Actor->FindComponentByClass<UTSAVSceneObjectComponent>();
		FEntry& Entry=Next.AddDefaulted_GetRef();
		Entry.Actor=Actor;
		Entry.Id=ATSAVLightingShow::SceneLightId(Actor);
		Entry.Name=Meta && !Meta->DisplayName.IsEmpty()?Meta->DisplayName.ToString():Actor->GetName();
		auto* Head=Cast<ATSAVDMXFixture>(Actor);
		if(const auto* Patch=Head?Head->GetFixturePatch():nullptr)
		{
			Entry.Universe=Patch->GetUniverseID();
			Entry.Channel=Patch->GetStartingChannel();
			Entry.Address=FString::Printf(TEXT("U%d.%03d"),Entry.Universe,Entry.Channel);
		}
		else Entry.Address=Head?TEXT("Unpatched"):TEXT("Room light");
	};
	for(TActorIterator<ATSAVDMXFixture> It(GetWorld());It;++It)Collect(*It);
	for(TActorIterator<ATSAVBasicLight> It(GetWorld());It;++It)Collect(*It);
	Next.Sort([](const FEntry& A,const FEntry& B)
	{
		if(A.Universe!=B.Universe)return A.Universe<B.Universe;
		if(A.Channel!=B.Channel)return A.Channel<B.Channel;
		if(A.Name!=B.Name)return A.Name<B.Name;
		if(A.Address!=B.Address)return A.Address<B.Address;
		return A.Id<B.Id;
	});
	// Room lights and duplicate, unpatched fixtures often share a display name.
	// Number equal labels in persistent ID order without renaming the scene actors.
	for(int32 First=0;First<Next.Num();)
	{
		int32 End=First+1;
		while(End<Next.Num() && Next[End].Name==Next[First].Name && Next[End].Address==Next[First].Address)++End;
		if(End-First>1)for(int32 I=First;I<End;++I)
			Next[I].Name+=FString::Printf(TEXT("  #%d"),I-First+1);
		First=End;
	}
	if(bForce || Next!=Roster)
	{
		Roster=MoveTemp(Next);
		RebuildLights();
		if(!bHouseSelected)SetLights(Picked);
	}

	TArray<FLight> Room;
	if(auto* Local=GetOwningLocalPlayer())
		if(auto* Sel=Local->GetSubsystem<UTSAVSelectionSubsystem>())
			for(auto* Actor:Sel->GetSelectedActors())if(UTSAVLightPanel::CanControl(Actor))Room.Add(Actor);
	if(bForce || RoomLights!=Room)
	{
		RoomLights=MoveTemp(Room);
		// Inspecting a screen or truss on the main monitor must not empty a detached desk.
		if(!RoomLights.IsEmpty() && !(bForce && bHouseSelected)){ForgetGroup(); SetLights(RoomLights);}
	}

	auto* Show=ATSAVLightingShow::Find(GetWorld());
	const int32 Current=Show?Show->GetRevision():INDEX_NONE;
	if(bForce || LastShow.Get()!=Show || Current!=Revision)
	{
		if(LastShow.Get()!=Show || !Show || (GroupAnchor!=INDEX_NONE &&
			!Show->GetData().Groups.ContainsByPredicate([this](const auto& G){return G.Number==GroupAnchor;})))ForgetGroup();
		LastShow=Show;
		Revision=Current;
		RebuildGroups();
	}
}

void UTSAVLightConsoleWidget::SetLights(TArray<FLight> Next,bool bFixtureClick)
{
	bHouseSelected=false;
	if(!bFixtureClick)
	{
		FixtureAnchor.Reset();
		BeforeRange.Reset();
	}
	Next.RemoveAll([](const FLight& Light){return !UTSAVLightPanel::CanControl(Light.Get());});
	// A patch edit can refresh the roster on the first tick after Aim.
	// Re-selecting identical targets would reset the in-progress gesture.
	const bool bKeepGesture=(Controls->IsTargeting() || Controls->IsDraggingFader()) && Picked==Next;
	Picked=MoveTemp(Next);
	if(!bKeepGesture)Controls->SelectConsoleLights(Picked);
	bConfirmDelete=false;
	Feedback.Reset();
}

void UTSAVLightConsoleWidget::PickHouse()
{
	// The ceiling rig is a venue setting, independent of show groups and DMX.
	CancelAim();
	ForgetGroup();
	SetLights({});
	bHouseSelected=true;
	if(auto* House=GetWorld()->GetSubsystem<UTSAVHouseLights>())House->RefreshRoom();
}

bool UTSAVLightConsoleWidget::Matches(const FEntry& Entry) const
{
	return Search.IsEmpty() || Entry.Name.Contains(Search) || Entry.Address.Contains(Search);
}

void UTSAVLightConsoleWidget::PickMatches(const FString& Prefix,bool bAdd)
{
	TArray<FLight> Next;
	for(const FEntry& Entry:Roster)
		if(Prefix.IsEmpty()?Matches(Entry):Entry.Name.StartsWith(Prefix))Next.Add(Entry.Actor);
	if(Next.IsEmpty()){Feedback=TEXT("No available lights match that selection.");return;}
	if(bAdd)
	{
		auto Combined=Picked;
		for(const auto& Light:Next)Combined.AddUnique(Light);
		SetLights(MoveTemp(Combined));
	}
	else {ForgetGroup();SetLights(MoveTemp(Next));}
}

void UTSAVLightConsoleWidget::PickFixture(FLight Light,bool bShift,bool bCtrl)
{
	if(!UTSAVLightPanel::CanControl(Light.Get()))return;
	if(bCtrl)
	{
		// A solo pick starts a fresh range, even if this light was already selected.
		if(GroupAnchor!=INDEX_NONE)ForgetGroup();
		SetLights({Light});
		FixtureAnchor=Light;
		return;
	}
	if(!RangedGroups.IsEmpty())ForgetGroup();
	if(bShift && FixtureAnchor.IsValid())
	{
		const int32 Start=Roster.IndexOfByPredicate([this](const FEntry& Item){return Item.Actor==FixtureAnchor;});
		const int32 End=Roster.IndexOfByPredicate([Light](const FEntry& Item){return Item.Actor==Light;});
		if(Start!=INDEX_NONE && End!=INDEX_NONE && Matches(Roster[Start]) && Matches(Roster[End]))
		{
			// Rebuild from the initial click so the range can shrink or reverse without
			// erasing earlier picks. Traversal order is also the effect chase order.
			auto Next=BeforeRange;
			const TSet<FLight> AlreadyPicked(Next);
			const int32 Step=Start<=End?1:-1;
			for(int32 I=Start;I!=End+Step;I+=Step)
			{
				const auto& Item=Roster[I];
				if(Matches(Item) && !AlreadyPicked.Contains(Item.Actor))Next.Add(Item.Actor);
			}
			SetLights(MoveTemp(Next),true);
			return;
		}
	}
	FixtureAnchor=Light;
	BeforeRange=Picked;
	const bool bRemove=BeforeRange.Remove(Light)>0;
	auto Next=BeforeRange;
	if(!bRemove)Next.Add(Light);
	SetLights(MoveTemp(Next),true);
}

void UTSAVLightConsoleWidget::ShowInRoom()
{
	if(auto* Local=GetOwningLocalPlayer())
		if(auto* Sel=Local->GetSubsystem<UTSAVSelectionSubsystem>())
		{
			TArray<AActor*> Targets;
			for(const auto& Light:Picked)if(UTSAVLightPanel::CanControl(Light.Get()))Targets.Add(Light.Get());
			if(!Targets.IsEmpty()){RoomLights=Picked;Sel->ReplaceSelection(Targets);}
		}
}

void UTSAVLightConsoleWidget::ForgetGroup()
{
	ActiveGroup=INDEX_NONE;
	GroupAnchor=INDEX_NONE;
	RangedGroups.Reset();
	bConfirmDelete=false;
	if(GroupName)GroupName->SetText(FText::GetEmpty());
}

void UTSAVLightConsoleWidget::Recall(int32 Number,bool bAdd,bool bExtend)
{
	const auto* Show=ATSAVLightingShow::Find(GetWorld());
	if(!Show)return;
	const auto& Groups=Show->GetData().Groups;
	const int32 End=Groups.IndexOfByPredicate([Number](const auto& G){return G.Number==Number;});
	if(End==INDEX_NONE)return;
	int32 Start=bExtend?Groups.IndexOfByPredicate([this](const auto& G){return G.Number==GroupAnchor;}):INDEX_NONE;
	if(Start==INDEX_NONE)Start=End;
	if(!bAdd)
	{
		// A range can be saved as a new group, but must not overwrite or delete its anchor.
		ForgetGroup();
		GroupAnchor=Groups[Start].Number;
		if(Start==End)
		{
			ActiveGroup=Number;
			GroupName->SetText(FText::FromString(Groups[End].Name));
		}
	}
	auto Next=bAdd?Picked:TArray<FLight>();
	TMap<FGuid,FLight> Available;
	for(const auto& Item:Roster)
		if(UTSAVLightPanel::CanControl(Item.Actor.Get()))Available.Add(Item.Id,Item.Actor);
	TSet<FLight> Seen(Next);
	int32 Missing=0;
	const int32 Step=Start<=End?1:-1;
	for(int32 I=Start;I!=End+Step;I+=Step)
	{
		if(Start!=End)RangedGroups.Add(Groups[I].Number);
		for(const auto& Id:Groups[I].Fixtures)
		{
			const auto* Light=Available.Find(Id);
			if(!Light){++Missing;continue;}
			if(!Seen.Contains(*Light)){Next.Add(*Light);Seen.Add(*Light);}
		}
	}
	SetLights(MoveTemp(Next));
	if(Missing)Feedback=FString::Printf(TEXT("%d locked, hidden or missing group members were skipped."),Missing);
}

void UTSAVLightConsoleWidget::Store(bool bUpdate)
{
	TArray<AActor*> Lights;
	for(const auto& Light:Picked)if(UTSAVLightPanel::CanControl(Light.Get()))Lights.Add(Light.Get());
	if(Lights.IsEmpty()){Feedback=TEXT("Select at least one light first.");return;}
	auto* Show=ATSAVLightingShow::Find(GetWorld(),true);
	if(!Show)return;
	const auto& Groups=Show->GetData().Groups;
	int32 Number=1;
	if(bUpdate)
	{
		Number=ActiveGroup;
		if(!Groups.ContainsByPredicate([Number](const auto& G){return G.Number==Number;}))return;
	}
	else
	{
		for(const auto& G:Groups)if(G.Number==Number)++Number;
	}
	FString Name=GroupName->GetText().ToString().TrimStartAndEnd();
	if(Name.IsEmpty())Name=FString::Printf(TEXT("Group %d"),Number);
	const FString Before=Show->CaptureTSAVState();
	if(!Show->StoreLightGroup(Number,Name,Lights)){Feedback=TEXT("Could not store that group.");return;}
	TSAVLightDesk::Remember(Show,Before);
	Refresh();
	Recall(Number);
	Feedback=FString::Printf(TEXT("%s   /   %d lights. Save the project to keep this group."),*Name,Lights.Num());
}

void UTSAVLightConsoleWidget::RemoveGroup()
{
	if(ActiveGroup==INDEX_NONE)return;
	if(!bConfirmDelete){bConfirmDelete=true;Feedback=TEXT("Confirm to delete this group. Fixtures will stay in the room.");return;}
	auto* Show=ATSAVLightingShow::Find(GetWorld());
	if(!Show)return;
	const FString Before=Show->CaptureTSAVState();
	if(Show->DeleteSlot(TEXT("Group"),ActiveGroup))
	{
		TSAVLightDesk::Remember(Show,Before);
		ForgetGroup();
		Refresh();
		Feedback=TEXT("Group removed.");
	}
}

void UTSAVLightConsoleWidget::RebuildLights()
{
	using namespace TSAVLightDesk;
	LightRows->ClearChildren();
	for(const FEntry& Entry:Roster)
	{
		if(!Matches(Entry))continue;
		const FLight Target=Entry.Actor;
		LightRows->AddSlot().AutoHeight().Padding(0,2,5,2)
		[SNew(SButton).ButtonStyle(TSAVDialog::ButtonStyle()).ContentPadding(FMargin(9,7))
			.ButtonColorAndOpacity_Lambda([this,Target]{return FSlateColor(Picked.Contains(Target)?Active:Button);})
			.OnClicked_Lambda([this,Target]
			{
				const auto Keys=FSlateApplication::Get().GetModifierKeys();
				PickFixture(Target,Keys.IsShiftDown(),Keys.IsControlDown());
				return FReply::Handled();
			})
			.ToolTipText_Lambda([Target,Name=Entry.Name]
			{
				if(!Target.IsValid())return FText::GetEmpty();
				const FVector P=Target->GetActorLocation();
				return FText::FromString(FString::Printf(TEXT("%s\nX %s    Y %s    Z %s"),*Name,
					*TSAVUnits::Length(P.X),*TSAVUnits::Length(P.Y),*TSAVUnits::Length(P.Z)));
			})
			[SNew(SHorizontalBox)
				+SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
				[SNew(SBox).WidthOverride(24)
					[SNew(STextBlock).Font(Font(11,true)).ColorAndOpacity(Mint)
						.Text_Lambda([this,Target]
						{
							const int32 Index=Picked.IndexOfByKey(Target);
							return Index==INDEX_NONE?FText::GetEmpty():FText::AsNumber(Index+1);
						})]]
				+SHorizontalBox::Slot().AutoWidth().Padding(0,0,9,0)
				[SNew(SBox).WidthOverride(7)[SNew(SBorder).BorderImage(Solid()).BorderBackgroundColor_Lambda([Target]
					{
						return FSlateColor(FLinearColor(Read(Target.Get(),TEXT("Red")),Read(Target.Get(),TEXT("Green")),Read(Target.Get(),TEXT("Blue"))));
					})]]
				+SHorizontalBox::Slot().FillWidth(1)
				[SNew(SVerticalBox)
					+SVerticalBox::Slot().AutoHeight()[SNew(STextBlock).Text(FText::FromString(Entry.Name)).Font(Font(10,true))
						.ColorAndOpacity(White).OverflowPolicy(ETextOverflowPolicy::Ellipsis)]
					+SVerticalBox::Slot().AutoHeight()[Label(Entry.Address,Muted,10)]]
				+SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(5,0,0,0)
				[SNew(STextBlock).Font(Font(10,true)).ColorAndOpacity(White).Text_Lambda([Target]
					{return FText::FromString(FString::Printf(TEXT("%.0f%%"),100*Read(Target.Get(),TEXT("Dimmer"))));})]]];
	}
	if(!LightRows->GetChildren()->Num())
		LightRows->AddSlot().AutoHeight().Padding(0,15)[Label(Roster.IsEmpty()?
			TEXT("Add a light from Lighting or unlock a visible fixture in the room."):TEXT("No matching lights."),Muted)];
}

void UTSAVLightConsoleWidget::RebuildGroups()
{
	using namespace TSAVLightDesk;
	GroupRows->ClearChildren();
	if(LastShow.IsValid())for(const auto& Group:LastShow->GetData().Groups)
	{
		const int32 N=Group.Number;
		const FString Name=Group.Name.IsEmpty()?FString::Printf(TEXT("Group %d"),N):Group.Name;
		GroupRows->AddSlot().AutoHeight().Padding(0,2,5,2)
		[SNew(SHorizontalBox)
			+SHorizontalBox::Slot().FillWidth(1)
			[SNew(SButton).ButtonStyle(TSAVDialog::ButtonStyle()).ContentPadding(FMargin(11,10))
				.ButtonColorAndOpacity_Lambda([this,N]{return FSlateColor(ActiveGroup==N || RangedGroups.Contains(N)?Active:Button);})
				.OnClicked_Lambda([this,N]{Recall(N,false,FSlateApplication::Get().GetModifierKeys().IsShiftDown());return FReply::Handled();})
				.ToolTipText(FText::FromString(Name))
				[SNew(SHorizontalBox)
					+SHorizontalBox::Slot().FillWidth(1)[SNew(STextBlock).Text(FText::FromString(Name)).ColorAndOpacity(White)
						.Font(Font(11,true)).OverflowPolicy(ETextOverflowPolicy::Ellipsis)]
					+SHorizontalBox::Slot().AutoWidth().Padding(6,0,0,0)[SNew(STextBlock).Text(FText::AsNumber(Group.Fixtures.Num())).ColorAndOpacity(Mint)]]]
			+SHorizontalBox::Slot().AutoWidth().Padding(4,0,0,0)
			[SNew(SBox).WidthOverride(36).ToolTipText(FText::FromString(TEXT("Add this group to the current selection")))
				[Action(TEXT("+"),[this,N]{Recall(N,true);})]]];
	}
	if(!GroupRows->GetChildren()->Num())
		GroupRows->AddSlot().AutoHeight().Padding(0,8)[Label(TEXT("Select lights in order, name your group and choose Save new."),Muted)];
}

TSharedRef<SWidget> UTSAVLightConsoleWidget::FixtureColumn()
{
	using namespace TSAVLightDesk;
	return SNew(SVerticalBox)
		+SVerticalBox::Slot().AutoHeight().Padding(0,0,0,12)[Label(TEXT("Fixtures"),White,15,true)]
		+SVerticalBox::Slot().AutoHeight().Padding(0,0,0,7)
		[SNew(SEditableTextBox).Style(TSAVDialog::FieldStyle()).Padding(FMargin(8,7)).Font(Font()).HintText(FText::FromString(TEXT("Search fixture or patch")))
			.Text(FText::FromString(Search))
			.OnTextChanged_Lambda([this](const FText& Value)
			{Search=Value.ToString().TrimStartAndEnd();if(LightRows)RebuildLights();})]
		+SVerticalBox::Slot().AutoHeight().Padding(0,0,0,5)
		[SNew(SHorizontalBox)
			+SHorizontalBox::Slot().FillWidth(1)[Action(TEXT("Select shown"),[this]{PickMatches(TEXT(""));})]
			+SHorizontalBox::Slot().FillWidth(1).Padding(4,0)[Action(TEXT("+ Add shown"),[this]{PickMatches(TEXT(""),true);})]
			+SHorizontalBox::Slot().FillWidth(.72f)[Action(TEXT("Clear"),[this]{ForgetGroup();SetLights({});})]]
		+SVerticalBox::Slot().AutoHeight().Padding(0,0,0,5)
		[SNew(SHorizontalBox)
			+SHorizontalBox::Slot().FillWidth(1.23f)[Action(TEXT("Downstage"),[this]{PickMatches(TEXT("Front "));})]
			+SHorizontalBox::Slot().FillWidth(1).Padding(4,0)[Action(TEXT("Upstage"),[this]{PickMatches(TEXT("Back "));})]
			+SHorizontalBox::Slot().FillWidth(1)[Action(TEXT("Uplights"),[this]{PickMatches(TEXT("Uplight "));})]]
		+SVerticalBox::Slot().AutoHeight().Padding(0,0,0,9)
		[SNew(SButton).ButtonStyle(TSAVDialog::ButtonStyle()).HAlign(HAlign_Center).ContentPadding(FMargin(6,8))
			.ButtonColorAndOpacity_Lambda([this]{return FSlateColor(bHouseSelected?Active:Button);})
			.ToolTipText(FText::FromString(TEXT("Select all ceiling lights. Adjust the house master or set every zone together.")))
			.OnClicked_Lambda([this]{PickHouse();return FReply::Handled();})
			[SNew(STextBlock).Font(Font(10,true)).ColorAndOpacity_Lambda([this]{return FSlateColor(bHouseSelected?Mint:White);})
				.Text_Lambda([this]
				{
					const auto* House=GetWorld()?GetWorld()->GetSubsystem<UTSAVHouseLights>():nullptr;
					if(!House || !House->IsActive())return FText::FromString(TEXT("House lights   /   Off"));
					if(House->GetSettings().bBlackout)return FText::FromString(TEXT("House lights   /   Blackout"));
					return FText::FromString(FString::Printf(TEXT("House lights   /   Master %.0f%%"),100.f*House->GetSettings().Master));
				})]]
		+SVerticalBox::Slot().FillHeight(1)[SNew(SScrollBox)+SScrollBox::Slot()[SAssignNew(LightRows,SVerticalBox)]]
		+SVerticalBox::Slot().AutoHeight().Padding(0,8,0,0)
		[SNew(SHorizontalBox)
			+SHorizontalBox::Slot().FillWidth(1).Padding(0,0,2,0)[SNew(SBox).IsEnabled_Lambda([this]{return !RoomLights.IsEmpty();})
				[Action(TEXT("Use room selection"),[this]{ForgetGroup();SetLights(RoomLights);})]]
			+SHorizontalBox::Slot().FillWidth(1).Padding(2,0,0,0)[SNew(SBox).IsEnabled_Lambda([this]{return !Picked.IsEmpty();})
				[Action(TEXT("Select in room"),[this]{ShowInRoom();})]]];
}

TSharedRef<SWidget> UTSAVLightConsoleWidget::GroupColumn()
{
	using namespace TSAVLightDesk;
	return SNew(SVerticalBox)
		+SVerticalBox::Slot().AutoHeight().Padding(0,0,0,12)[Label(TEXT("Groups"),White,15,true)]
		+SVerticalBox::Slot().AutoHeight().Padding(0,0,0,7)
		[SAssignNew(GroupName,SEditableTextBox).Style(TSAVDialog::FieldStyle()).Padding(FMargin(8,7)).Font(Font()).HintText(FText::FromString(TEXT("Group name")))]
		+SVerticalBox::Slot().AutoHeight().Padding(0,0,0,6)
		[SNew(SHorizontalBox).IsEnabled_Lambda([this]{return !Picked.IsEmpty();})
			+SHorizontalBox::Slot().FillWidth(1).Padding(0,0,2,0)[Action(TEXT("Save new"),[this]{Store(false);},true)]
			+SHorizontalBox::Slot().FillWidth(1).Padding(2,0,0,0)[SNew(SBox).IsEnabled_Lambda([this]{return ActiveGroup!=INDEX_NONE;})
				[Action(TEXT("Update"),[this]{Store(true);})]]]
		+SVerticalBox::Slot().AutoHeight().Padding(0,6,0,10)[Label(TEXT("Click to recall. Shift-click for a range. Use + to add a group."),Muted,10)]
		+SVerticalBox::Slot().FillHeight(1)[SNew(SScrollBox)+SScrollBox::Slot()[SAssignNew(GroupRows,SVerticalBox)]]
		+SVerticalBox::Slot().AutoHeight().Padding(0,8,0,0)
		[SNew(SBox).IsEnabled_Lambda([this]{return ActiveGroup!=INDEX_NONE;})
			[SNew(SButton).ButtonStyle(TSAVDialog::ButtonStyle()).HAlign(HAlign_Center).ContentPadding(FMargin(5,8))
				.ButtonColorAndOpacity(Button).OnClicked_Lambda([this]{RemoveGroup();return FReply::Handled();})
				[SNew(STextBlock).Font(Font(10,true)).ColorAndOpacity(FLinearColor(1,.56f,.42f))
					.Text_Lambda([this]{return FText::FromString(bConfirmDelete?TEXT("Confirm delete"):TEXT("Delete selected group"));})]]];
}

TSharedRef<SWidget> UTSAVLightConsoleWidget::RebuildWidget()
{
	using namespace TSAVLightDesk;
	Controls=CreateWidget<UTSAVLightPanel>(GetOwningPlayer());
	if(!Controls)return Label(TEXT("Light controls unavailable."));
	Controls->OnAimChanged=[Weak=TWeakObjectPtr<UTSAVLightConsoleWidget>(this)](bool bActive)
	{
		if (Weak.IsValid()) Weak->AimChanged(bActive);
	};
	Controls->SelectConsoleLights({});
	const auto FixtureAttributes=SNew(SVerticalBox)
		+SVerticalBox::Slot().AutoHeight().Padding(0,0,0,12)
		[SNew(STextBlock).Font(Font(15,true)).ColorAndOpacity(Mint).Text_Lambda([this]
			{return FText::FromString(FString::Printf(TEXT("%d selected"),Picked.Num()));})]
		+SVerticalBox::Slot().AutoHeight()[SNew(SBox)
			.Visibility_Lambda([this]{return Picked.IsEmpty()?EVisibility::Visible:EVisibility::Collapsed;})
			[Label(TEXT("Pick fixtures or a group to aim in 3D and edit intensity, color, position and effects."),Muted)]]
		+SVerticalBox::Slot().FillHeight(1)[Controls->TakeWidget()];
	const auto Attributes=SNew(SWidgetSwitcher).WidgetIndex_Lambda([this]{return bHouseSelected?1:0;})
		+SWidgetSwitcher::Slot()[FixtureAttributes]
		+SWidgetSwitcher::Slot()[TSAVHousePanel::Make(GetWorld(),true)];
	auto Column=[](TSharedRef<SWidget> Content)
	{
		return SNew(SBorder).BorderImage(Solid()).BorderBackgroundColor(Panel).Padding(15)[Content];
	};
#if !UE_BUILD_SHIPPING
	if(FApp::IsUnattended() && FParse::Param(FCommandLine::Get(),TEXT("TSAVHousePanel")))bHouseTab=true;
#endif
	auto Tab=[this](const TCHAR* Name,bool bHouse)
	{
		return SNew(SButton).ButtonStyle(TSAVDialog::ButtonStyle()).ContentPadding(FMargin(10,8))
			.ButtonColorAndOpacity_Lambda([this,bHouse]{return FSlateColor(bHouseTab==bHouse?Active:Button);})
			.OnClicked_Lambda([this,bHouse]
			{
				if(bHouse)CancelAim();
				bHouseTab=bHouse;
				return FReply::Handled();
			})
			[SNew(STextBlock).Font(Font(11,true)).Text(FText::FromString(Name))
				.ColorAndOpacity_Lambda([this,bHouse]{return FSlateColor(bHouseTab==bHouse?Mint:White);})];
	};
	const auto Root=SNew(SBorder).BorderImage(Solid()).BorderBackgroundColor(Dark).Padding(16)
		[SNew(SVerticalBox)
			+SVerticalBox::Slot().AutoHeight().Padding(0,0,0,12)
			[SNew(SHorizontalBox)
				+SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0,0,16,0)
				[SNew(STextBlock).Text(FText::FromString(TEXT("Light console"))).Font(Font(17,true)).ColorAndOpacity(White)]
				+SHorizontalBox::Slot().AutoWidth()[Tab(TEXT("Fixtures & groups"),false)]
				+SHorizontalBox::Slot().AutoWidth().Padding(5,0)[Tab(TEXT("House lights"),true)]
				+SHorizontalBox::Slot().AutoWidth().Padding(0,0,5,0)
				[Action(TEXT("Patch"),[this]{CancelAim();if(LightingHost.IsValid())LightingHost->LightingAction(ETSAVMenuAction::OpenLightPatch);},true)]
				+SHorizontalBox::Slot().AutoWidth()[TSAVLightingMenu::Button(LightingHost)]
				+SHorizontalBox::Slot().AutoWidth().Padding(5,0)
				[Action(TEXT("Scenes"),[this]{CancelAim();if(LightingHost.IsValid())LightingHost->LightingAction(ETSAVMenuAction::OpenLightingShow);})]
				+SHorizontalBox::Slot().AutoWidth()[TSAVLightingMenu::BlindButton(GetWorld(),FSimpleDelegate::CreateWeakLambda(this,[this]{
					CancelAim(); Refresh();
				}))]
				+SHorizontalBox::Slot().FillWidth(1).VAlign(VAlign_Center).HAlign(HAlign_Right).Padding(0,0,10,0)
				[SNew(STextBlock).OverflowPolicy(ETextOverflowPolicy::Ellipsis).Font(Font(11,true)).ColorAndOpacity(FLinearColor(1,.66f,.29f)).Text_Lambda([this]
				{
					const auto* Out=GetWorld()?GetWorld()->GetSubsystem<UTSAVArtNetOutput>():nullptr;
					if(Out && Out->Sending())return FText::FromString(Out->IsDark()?TEXT("Art-Net blackout"):
						LastShow.IsValid()&&LastShow->IsBlind()?TEXT("Art-Net held"):TEXT("Art-Net live"));
					return FText::GetEmpty();
				})]
				+SHorizontalBox::Slot().AutoWidth()[Action(TEXT("Close"),[this]{RemoveFromParent();})]]
			+SVerticalBox::Slot().AutoHeight()[TSAVLightingMenu::BlindStatus(GetWorld())]
			+SVerticalBox::Slot().FillHeight(1)
			[SNew(SWidgetSwitcher).WidgetIndex_Lambda([this]{return bHouseTab?1:0;})
			+SWidgetSwitcher::Slot()[SNew(SHorizontalBox)
				+SHorizontalBox::Slot().FillWidth(36)[Column(FixtureColumn())]
				+SHorizontalBox::Slot().FillWidth(26).Padding(10,0)[Column(GroupColumn())]
				+SHorizontalBox::Slot().FillWidth(38)[Column(Attributes)]]
			+SWidgetSwitcher::Slot()[TSAVHousePanel::Make(GetWorld())]]
			+SVerticalBox::Slot().AutoHeight().Padding(0,10,0,0)
			[SNew(STextBlock).Font(Font(10)).ColorAndOpacity(Muted).AutoWrapText(true)
				.Visibility_Lambda([this]{return bHouseTab?EVisibility::Collapsed:EVisibility::Visible;})
				.Text_Lambda([this]
				{
					if(!Feedback.IsEmpty())return FText::FromString(Feedback);
					return FText::FromString(bHouseSelected?
						TEXT("All ceiling lights selected. Adjust the master to preserve zone levels. Choose a fixture or group to switch back."):
						TEXT("Click to toggle. Ctrl-click selects one fixture. Shift-click selects a range. Drag mixed faders from center to adjust each light. Type a value to match them."));
				})]];
	Refresh(true);
	return Root;
}

#if !UE_BUILD_SHIPPING
bool UTSAVLightConsoleWidget::CheckConsole()
{
	// LightTools supplies two moving fixtures, a spot, and a locked fixture in the room selection.
	if(Picked.Num()!=3 || !Controls)return false;
	const auto Original=Picked;
	auto* Head=Cast<ATSAVDMXFixture>(Picked[0].Get());
	if(!Head)return false;
	GroupName->SetText(FText::FromString(TEXT("Console test")));
	Store(false);
	const int32 Number=ActiveGroup;
	if(Number<1)return false;
	ForgetGroup();
	SetLights({});
	Recall(Number);
	if(Picked!=Original)return false;
	PickFixture(Original.Last());
	if(Picked.Num()!=2)return false;
	Recall(Number,true);
	if(Picked!=Original)return false;
	Controls->ApplyQuickLook(Head,{{TEXT("Dimmer"),.421f}},nullptr);
	for(const auto& Light:Picked)
		if(!FMath::IsNearlyEqual(TSAVLightDesk::Read(Light.Get(),TEXT("Dimmer")),.421f,.0001f))return false;
	auto* History=GetGameInstance()->GetSubsystem<UTSAVCommandSubsystem>();
	if(!History || !History->Undo())return false;

	// The console can target a subset while the original room selection stays intact.
	auto* PC=Cast<ATSAVPlayerController>(GetOwningPlayer());
	auto* Selection=GetOwningLocalPlayer()->GetSubsystem<UTSAVSelectionSubsystem>();
	auto* Spot=Cast<ATSAVBasicSpot>(Original[1].Get());
	if (!PC || !Selection || !Spot) return false;
	const auto Room=Selection->GetSelectedActors();
	PickHouse();
	Refresh();
	if(!bHouseSelected || bHouseTab || !Picked.IsEmpty() || Controls->IsOpen() ||
		ActiveGroup!=INDEX_NONE || Selection->GetSelectedActors()!=Room) return false;
	Recall(Number);
	if(bHouseSelected || !Controls->IsOpen() || Picked!=Original)return false;
	UE_LOG(LogTSAVPrevisRuntime,Display,TEXT("TSAV_CONSOLE_HOUSE_PASS select=1 groupReturn=1 roomUnchanged=1"));
	const auto Pose=Spot->GetActorTransform();
	ForgetGroup();
	SetLights({Original[0],Original[2]});
	const FVector Right(0,-200,315), Left(0,200,315);
	for (const bool bCross : {false,true})
	{
		Controls->BeginReviewAim(false,bCross);
		auto* Aim=PC->GetAimPanel();
		if (Aim!=Controls || Aim->AimTargets()!=TArray<AActor*>{Original[0].Get(),Original[2].Get()}) return false;
		// Simulate a stale patch row at the exact point where a roster poll
		// used to interrupt a selection that had not changed.
		if(Roster.IsEmpty())return false;
		Roster[0].Address=TEXT("Stale patch");
		Refresh();
		if(PC->GetAimPanel()!=Aim || Roster.IsEmpty() || Roster[0].Address==TEXT("Stale patch"))return false;
		Aim->AimAtCursor(Right,FVector::DownVector,true);
		if (!Aim->IsDrawingLine() || !Aim->UpdateAimLine(Left,FVector::DownVector,true) || PC->GetAimPanel() ||
			!Pose.Equals(Spot->GetActorTransform(),.0001) || !History->Undo()) return false;
	}
	Recall(Number);
	Controls->BeginReviewAim(true);
	if (PC->GetAimPanel()!=Controls || !Controls->ActiveAimLight()) return false;
	CancelAim();
	if (PC->GetAimPanel()) return false;
	Controls->BeginReviewAim();
	if (PC->GetAimPanel()!=Controls || Controls->AimTargets().Num()!=3) return false;
	Controls->AimAtCursor(Left,FVector::DownVector);
	if (PC->GetAimPanel() || Pose.Equals(Spot->GetActorTransform(),.0001) || !History->Undo() ||
		!Pose.Equals(Spot->GetActorTransform(),.0001) || Selection->GetSelectedActors()!=Room ||
		ActiveGroup!=Number || Picked!=Original) return false;
	UE_LOG(LogTSAVPrevisRuntime,Display,TEXT("TSAV_CONSOLE_AIM_PASS subset=2 group=3 even=1 cross=1 step=1 cancel=1 roomUnchanged=1 undo=1"));

	if(Roster.Num()<3)return false;
	const FLight A=Roster[0].Actor,B=Roster[1].Actor,C=Roster[2].Actor;
	// Ctrl replaces a recalled group, stays selected on repeat and resets the Shift anchor.
	const auto CtrlClick=[this](FLight Light){PickFixture(Light,false,true);};
	CtrlClick(Original[0]);
	if(Picked!=TArray<FLight>{Original[0]} || GroupAnchor!=INDEX_NONE || ActiveGroup!=INDEX_NONE ||
		Controls->AimTargets()!=TArray<AActor*>{Original[0].Get()})return false;
	CtrlClick(Original[0]);
	if(Picked!=TArray<FLight>{Original[0]})return false;
	SetLights({B});
	PickFixture(A);
	PickFixture(C,true,true);
	if(Picked!=TArray<FLight>{C})return false;
	PickFixture(B,true);
	if(Picked!=TArray<FLight>{C,B})return false;
	PickHouse();
	CtrlClick(A);
	Refresh();
	if(bHouseSelected || !Controls->IsOpen() || Picked!=TArray<FLight>{A} || Selection->GetSelectedActors()!=Room)return false;
	UE_LOG(LogTSAVPrevisRuntime,Display,TEXT("TSAV_CONSOLE_CTRL_PASS exclusive=1 repeat=1 range=1 house=1 roomUnchanged=1"));
	SetLights({});
	PickFixture(C);
	PickFixture(A,true);
	if(Picked!=TArray<FLight>{C,B,A})return false;
	PickFixture(B,true);
	if(Picked!=TArray<FLight>{C,B})return false;
	SetLights({B});
	PickFixture(A);
	PickFixture(C,true);
	if(Picked!=TArray<FLight>{B,A,C})return false;
	{
		// A filtered row in the middle of the patch must never get included.
		TGuardValue<FString> Query(Search,TEXT("QA visible"));
		TGuardValue<FString> FirstLabel(Roster[0].Name,Search);
		TGuardValue<FString> ThirdLabel(Roster[2].Name,Search);
		SetLights({});
		PickFixture(A);
		PickFixture(C,true);
		if(Picked!=TArray<FLight>{A,C})return false;
	}
	// Nonconsecutive group numbers, overlapping membership and reversed selection.
	auto* Show=ATSAVLightingShow::Find(GetWorld());
	if(!Show || Show->GetData().Groups.IsEmpty())return false;
	const int32 Start=Show->GetData().Groups.Last().Number+1;
	if(!Show->StoreLightGroup(Start,TEXT("Range A"),{A.Get()}) ||
		!Show->StoreLightGroup(Start+2,TEXT("Range B"),{B.Get()}) ||
		!Show->StoreLightGroup(Start+4,TEXT("Range C"),{C.Get(),A.Get()}))return false;
	Refresh();
	Recall(Start);
	Recall(Start+4,false,true);
	if(Picked!=TArray<FLight>{A,B,C} || ActiveGroup!=INDEX_NONE || RangedGroups.Num()!=3)return false;
	Recall(Start+2,false,true);
	if(Picked!=TArray<FLight>{A,B} || RangedGroups.Num()!=2)return false;
	Recall(Start+4);
	Recall(Start,false,true);
	if(Picked!=TArray<FLight>{C,A,B} || RangedGroups.Num()!=3)return false;
	for(int32 N=Start;N<=Start+4;N+=2)if(!Show->DeleteSlot(TEXT("Group"),N))return false;
	Refresh();
	if(GroupAnchor!=INDEX_NONE || !RangedGroups.IsEmpty())return false;
	UE_LOG(LogTSAVPrevisRuntime,Display,TEXT("TSAV_CONSOLE_RANGES_PASS reverse=1 shrink=1 filtered=1 preserve=1 groups=3 overlap=1"));
	PickMatches(TEXT("Front "));
	if(Picked.IsEmpty())return false;
	for(const auto& Light:Picked)if(!UTSAVLightPanel::CanControl(Light.Get()))return false;
	return true;
}
#endif
