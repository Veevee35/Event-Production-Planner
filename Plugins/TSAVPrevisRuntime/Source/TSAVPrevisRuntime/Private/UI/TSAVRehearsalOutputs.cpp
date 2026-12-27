// Copyright TSAV. All Rights Reserved.
#include "UI/STSAVProduction.h"
#include "EngineUtils.h"
#include "TSAVVideoSwitcher.h"
#include "Lighting/TSAVArtNetOutput.h"
#include "Timeline/TSAVTimeline.h"
#include "Video/TSAVCameraActor.h"

namespace TSAVRehearsal
{
	using Port=ETSAVOutput;
	static const TCHAR* Name(Port Kind)
	{
		switch(Kind)
		{
		case Port::Midi:return TEXT("MIDI out");
		case Port::ArtNet:return TEXT("Direct Art-Net");
		case Port::DMX:return TEXT("DMX output ports");
		case Port::Visca:return TEXT("PTZ / VISCA");
		case Port::NDI:return TEXT("NDI Program");
		default:return TEXT("");
		}
	}
	static FString Describe(UWorld* World,Port Kind)
	{
		switch(Kind)
		{
		case Port::Midi:
			if(auto* T=World->GetSubsystem<UTSAVTimeline>())
			{
				const auto Device=T->Port(false);
				return (Device.IsEmpty()?FString(TEXT("No output selected")):Device)+(T->Armed(false)?TEXT("   /   armed"):TEXT("   /   arm in Timeline"));
			}
			break;
		case Port::ArtNet:
			if(auto* Out=World->GetSubsystem<UTSAVArtNetOutput>();Out && Out->Sending())return TEXT("Sending Art-Net");
			return TEXT("Check the adapter, destinations and universes in Lighting before starting.");
		case Port::DMX:
			if(auto* Show=ATSAVLightingShow::Find(World);Show && Show->bNetworkOutput)return TEXT("Legacy ports enabled");
			return TEXT("Review patched ports in DMX connections, then enable in Light show.");
		case Port::Visca:
		{
			TArray<FString> Destinations;
			for (TActorIterator<ATSAVCameraActor> It(World);It;++It)
				if(It->bEnableViscaOverIp)Destinations.AddUnique(It->ViscaIpAddress+TEXT(":")+FString::FromInt(It->ViscaPort));
			return Destinations.IsEmpty()?TEXT("No enabled VISCA destinations."):
				TEXT("Commands can resume immediately on approval. Targets: ")+FString::Join(Destinations,TEXT(", "));
		}
		case Port::NDI:
			for (TActorIterator<ATSAVVideoSwitcher> It(World);It;++It)
				return It->GetNDIProgramName()+TEXT("   /   ")+It->GetNDIProgramStatus();
			return TEXT("No switcher. Start NDI in Video switcher.");
		default:break;
		}
		return {};
	}
}

void STSAVProduction::Lock()
{
	auto* W=World();
	auto* Policy=UTSAVOutputPolicy::Find(W);
	if (!Policy) return;
	// Release held MIDI notes before closing the device. Never restart any sender on unlock.
	if(auto* T=W->GetSubsystem<UTSAVTimeline>()) T->Arm(false,false);
	Policy->LockAll();
	if(auto* Out=W->GetSubsystem<UTSAVArtNetOutput>())Out->Stop(TEXT("Private rehearsal"));
	for(TActorIterator<ATSAVLightingShow> It(W);It;++It)It->bNetworkOutput=false;
	for(TActorIterator<ATSAVVideoSwitcher> It(W);It;++It)It->StopNDIProgram();
	Message=TEXT("All five outputs locked for this app session. Inputs and local previews stay available.");
	Outputs();
}

void STSAVProduction::Outputs()
{
	using namespace TSAVRehearsal;
	auto* W=World();
	auto* Policy=UTSAVOutputPolicy::Find(W);
	if (!Policy) return;
	Body->ClearChildren();
	Body->AddSlot()[Label(TEXT("Private rehearsal"),TSAVDialog::Accent,14)];
	Body->AddSlot().Padding(0,6,8,12)[Label(TEXT("Stop network and MIDI sends while running the virtual show. Playback audio stays local. This does not black out receivers or stop physical equipment already moving."),TSAVDialog::Muted)];
	if (!Policy->All())
		Body->AddSlot().HAlign(HAlign_Left).Padding(0,0,0,8)[Button(TEXT("Lock all show outputs"),[this]{Lock();},TSAVDialog::Action)];
	for(int32 Index=0;Index<int32(Port::Count);++Index)
	{
		const auto Kind=Port(Index);
		const bool Locked=Policy->Locked(Kind);
		auto Detail=SNew(SVerticalBox);
		Detail->AddSlot().AutoHeight()[Label(FString(Name(Kind))+(Locked?TEXT("   /   Locked"):TEXT("   /   Allowed")),Locked?TSAVDialog::Accent:TSAVDialog::Label,12)];
		Detail->AddSlot().AutoHeight().Padding(0,4,10,0)[Label(Describe(W,Kind),TSAVDialog::Muted,10)];
		auto Row=SNew(SHorizontalBox);
		Row->AddSlot().FillWidth(1)[Detail];
		if(Locked)Row->AddSlot().AutoWidth().VAlign(VAlign_Center)[Button(TEXT("Review"),[this,Kind]{Review(Kind);})];
		Body->AddSlot().Padding(0,9,12,9)[Row];
	}
	Body->AddSlot().Padding(0,7)[Label(TEXT("Permissions apply to every desk and show until the application closes. Each protocol needs separate approval. Allowed means the operator may start output."),TSAVDialog::Muted,10)];
}
void STSAVProduction::Review(ETSAVOutput Output)
{
	using namespace TSAVRehearsal;
	if(!World())return;
	Body->ClearChildren();
	Message.Reset();
	const auto Description=Describe(World(),Output);
	Body->AddSlot()[Label(FString(TEXT("Allow "))+Name(Output)+TEXT("?"),TSAVDialog::WarmAccent,15)];
	Body->AddSlot().Padding(0,12)[Label(Description)];
	Body->AddSlot().Padding(0,12)[Label(TEXT("Review connected equipment and downstream routing before permitting sends. Other protocol locks stay in place."),TSAVDialog::Muted)];
	Body->AddSlot()[SNew(SHorizontalBox)
		+SHorizontalBox::Slot().AutoWidth()[Button(TEXT("Keep locked"),[this]{Outputs();})]
		+SHorizontalBox::Slot().AutoWidth().Padding(10,0)[Button(FString(TEXT("Allow "))+Name(Output),[this,Output,Description]{
			auto* Policy=UTSAVOutputPolicy::Find(World());
			if(!Policy || !Policy->Locked(Output))return;
			if(Description!=TSAVRehearsal::Describe(World(),Output)){Review(Output); Message=TEXT("The destination changed. Review again.");return;}
			Policy->Permit(Output);
			Message=FString(TSAVRehearsal::Name(Output))+TEXT(" permitted.");
			Outputs();
		},TSAVDialog::Danger)]];
}
