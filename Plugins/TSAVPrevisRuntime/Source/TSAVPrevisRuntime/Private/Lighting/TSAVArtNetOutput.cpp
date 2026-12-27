// Copyright TSAV. All Rights Reserved.
#include "Lighting/TSAVArtNetOutput.h"
#include "TSAVOutputPolicy.h"
#include "Lighting/TSAVArtChannels.h"
#include "Lighting/TSAVLightingShow.h"
#include "TSAVDMXFixtureCatalog.h"
#include "TSAVDMXFixture.h"
#include "Library/DMXEntityFixturePatch.h"
#include "Library/DMXEntityFixtureType.h"
#include "EngineUtils.h"
#include "SocketSubsystem.h"
#include "Sockets.h"
#include "Interfaces/IPv4/IPv4Address.h"
#include "Misc/ConfigCacheIni.h"

#if !UE_BUILD_SHIPPING
namespace TSAVArtQA { extern int32 ReviewPort; }
#endif

namespace TSAVDirect
{
	static constexpr int32 UDPPort=6454;
	static constexpr auto Section=TEXT("TSAV.ArtNet");
	static bool Host(const FString& Text)
	{
		FIPv4Address IP;
		return FIPv4Address::Parse(Text,IP) && IP.ToString()==Text && IP.A>0 && IP.A<224 && IP.D!=255;
	}
	static bool Destinations(const FString& Nodes,TArray<FString>& List)
	{
		Nodes.ParseIntoArray(List,TEXT(","),false);
		if(List.IsEmpty()||List.Num()>16) return false;
		TSet<FString> Seen;
		for(FString& S:List)
		{
			S.TrimStartAndEndInline();
			if(!Host(S)||Seen.Contains(S))return false;
			Seen.Add(S);
		}
		return true;
	}
	static TSharedPtr<FInternetAddr> Endpoint(ISocketSubsystem& Sockets,const FString& HostIP)
	{
		auto Address=Sockets.CreateInternetAddr(FNetworkProtocolTypes::IPv4);
		bool bValid=false;
		Address->SetIp(*HostIP,bValid);
		int32 Port=UDPPort;
#if !UE_BUILD_SHIPPING
		if (HostIP.StartsWith(TEXT("127."))) Port=TSAVArtQA::ReviewPort;
#endif
		Address->SetPort(Port);
		if(!bValid)return nullptr;
		return Address;
	}
	static bool SamePatch(const FTSAVArtReview& A,const FTSAVArtReview& B)
	{
		if(A.Lights.Num()!=B.Lights.Num())return false;
		for(const auto& Item:A.Lights)
		{
			const auto* Other=B.Lights.Find(Item.Key);
			if(!Other||!(*Other==Item.Value))return false;
		}
		return true;
	}
}
void UTSAVArtNetOutput::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
	if(GConfig && !FApp::IsUnattended())
	{
		GConfig->GetString(TSAVDirect::Section,TEXT("Adapter"),Current.Adapter,GGameUserSettingsIni);
		GConfig->GetString(TSAVDirect::Section,TEXT("Nodes"),Current.Nodes,GGameUserSettingsIni);
		GConfig->GetInt(TSAVDirect::Section,TEXT("First"),Current.First,GGameUserSettingsIni);
		GConfig->GetInt(TSAVDirect::Section,TEXT("Port"),Current.Port,GGameUserSettingsIni);
		GConfig->GetInt(TSAVDirect::Section,TEXT("Count"),Current.Count,GGameUserSettingsIni);
	}
}
void UTSAVArtNetOutput::Deinitialize()
{
	Stop(); Super::Deinitialize();
}
TStatId UTSAVArtNetOutput::GetStatId() const
{
	RETURN_QUICK_DECLARE_CYCLE_STAT(UTSAVArtNetOutput,STATGROUP_Tickables);
}
TArray<FString> UTSAVArtNetOutput::Adapters()
{
	TArray<FString> Result;
	TArray<TSharedPtr<FInternetAddr>> Addresses;
	if(auto* S=ISocketSubsystem::Get(PLATFORM_SOCKETSUBSYSTEM))S->GetLocalAdapterAddresses(Addresses);
	for(const auto& A:Addresses) if(A&&TSAVDirect::Host(A->ToString(false)))Result.AddUnique(A->ToString(false));
	Result.AddUnique(TEXT("127.0.0.1"));
	return Result;
}
void UTSAVArtNetOutput::FitPatch(FTSAVArtRoute& Route) const
{
	int32 Low=64000,High=0;
	for(TActorIterator<ATSAVDMXFixture> It(GetWorld());It;++It)
	{
		auto* P=It->GetFixturePatch();
		if(!P||It->IsShowAccessory())continue;
		Low=FMath::Min(Low,P->GetUniverseID());
		High=FMath::Max(High,P->GetUniverseID());
	}
	Route.First=High>0?Low:1;
	Route.Count=High>0?High-Low+1:1;
}
bool UTSAVArtNetOutput::Review(const FTSAVArtRoute& Route,FTSAVArtReview& Result)
{
	Result={};
	auto Fail=[&](const TCHAR* MessageText){Result.Error=MessageText;return false;};
	if(Route.First<1||Route.Count<1||int64(Route.First)+Route.Count>64000||Route.Port<0||int64(Route.Port)+Route.Count>32768)
		return Fail(TEXT("Use local universes 1-63999 and Art-Net addresses 0-32767. Check both ends of the range."));
	if(Route.Adapter!=TEXT("0.0.0.0")&&!TSAVDirect::Host(Route.Adapter))return Fail(TEXT("Pick an adapter on this computer."));
	TArray<FString> Hosts;
	if(!TSAVDirect::Destinations(Route.Nodes,Hosts))return Fail(TEXT("Enter the lighting node IPv4 address. For multiple nodes, separate up to 16 unique addresses with commas."));
	if(!Catalog)Catalog=Cast<UTSAVDMXFixtureCatalog>(UTSAVDMXFixtureCatalog::DefaultCatalogPath.TryLoad());
	if(!Catalog)return Fail(TEXT("Cannot check the fixture library. Output remains off."));
	return Collect(Route,Result,EFrame::Review);
}
bool UTSAVArtNetOutput::Collect(const FTSAVArtRoute& Route,FTSAVArtReview& Result,EFrame Frame)
{
	if(auto* S=ATSAVLightingShow::Find(GetWorld());S&&S->bNetworkOutput)
	{
		Result.Error=TEXT("Disable legacy DMX output in Advanced console before using direct Art-Net.");return false;
	}
	const bool bLive=Frame!=EFrame::Review;
	TMap<int32,TBitArray<>> Used;
	if(bLive && Frame!=EFrame::ValidateHeld)for(auto& Pair:Result.Frames)FMemory::Memzero(Pair.Value.GetData(),512);
	int32 Count=0;
	for(TActorIterator<ATSAVDMXFixture> It(GetWorld());It;++It)
	{
		auto* P=It->GetFixturePatch();
		if(!P){if(!bLive)++Result.Outside;continue;}
		const int32 U=P->GetUniverseID(), A=P->GetStartingChannel(), N=P->GetChannelSpan();
		if(U<Route.First||U>=Route.First+Route.Count){if(!bLive)++Result.Outside;continue;}
		auto Fail=[&](const FString& Reason)
		{
			Result.Error=FString::Printf(TEXT("U%d.%03d   %s   %s"),U,A,*It->FixtureDefinitionId.ToString().Left(60),*Reason);return false;
		};
		if(A<1||N<1||N>512||A>513-N||!P->GetActiveMode())return Fail(TEXT("Invalid DMX address or mode."));
		const FTSAVArtPatchEntry Entry{P,It->FixtureDefinitionId,U,A,N,P->GetActiveModeIndex()};
		++Count;
		if(bLive)
		{
			const auto* Prior=Result.Lights.Find(*It);
			if(!Prior||!(*Prior==Entry))return Fail(TEXT("Patch changed. Review it again before restarting."));
			if(Frame==EFrame::ValidateHeld)continue;
		}
		else
		{
			const auto* Def=Catalog->FindFixture(It->FixtureDefinitionId);
			if(!Def||!Def->IsLightOption()||It->IsShowAccessory()||Def->bReviewPatch||Def->bUsesInvalidProfileFallback||
				Def->GDTFModeName==TEXT("TSAV Safe 9 Channel")||P->GetActiveMode()->ModeName==TEXT("TSAV Safe 9 Channel")||
				!P->GetActiveMode()->ModeName.Equals(Def->GDTFModeName,ESearchCase::IgnoreCase))
				return Fail(TEXT("Unverified, preview-only or non-light profile. Move it to an unused universe or select a verified mode."));
			auto& Bits=Used.FindOrAdd(U);
			if(Bits.IsEmpty())Bits.Init(false,512);
			for(int32 J=A-1;J<A-1+N;++J)
			{
				if(Bits[J])return Fail(FString::Printf(TEXT("Address collision at channel %d. Repatch one fixture."),J+1));
				Bits[J]=true;
			}
			Result.Lights.Add(*It,Entry);
			Result.Frames.FindOrAdd(U).SetNumZeroed(512);
			Result.Summary.Add(FString::Printf(TEXT("U%05d.%03d-%03d    >    Art %d    |    %s    |    %s"),U,A,A+N-1,Route.Port+U-Route.First,*Def->DisplayName.ToString(),*P->GetActiveMode()->ModeName));
		}
		FString Error;
		if(!TSAVArtChannels::Write(**It,Result.Frames.FindChecked(U),Frame==EFrame::Blackout,Error))return Fail(Error);
	}
	if(!Count||Count!=Result.Lights.Num())
	{
		Result.Error=bLive?TEXT("Fixture removed or repatched. Check the new patch before sending."):TEXT("No patched fixtures in this range. Add DMX lights or choose Fit to patch.");
		return false;
	}
	if(!bLive)Result.Summary.Sort();
	return true;
}

bool UTSAVArtNetOutput::Start(const FTSAVArtRoute& Route,const FTSAVArtReview& Approved)
{
	if (UTSAVOutputPolicy::Blocked(this,ETSAVOutput::ArtNet)) {Note=TEXT("Private rehearsal locks Art-Net. Review Outputs first."); return false;}
	if(Sending())return false;
	if(const auto* Show=ATSAVLightingShow::Find(GetWorld());Show && Show->IsBlind())
	{
		Note=TEXT("Leave Blind before starting a new Art-Net output.");
		return false;
	}
	if(!Review(Route,Active)){Note=Active.Error;return false;}
	if(!TSAVDirect::SamePatch(Active,Approved)){Note=TEXT("The patch changed. Run Check patch again.");return false;}
	auto Fail=[this](const TCHAR* Reason){Stop(Reason);return false;};
	auto* S=ISocketSubsystem::Get(PLATFORM_SOCKETSUBSYSTEM);
	if(!S)return Fail(TEXT("Networking unavailable."));
	TArray<FString> Hosts;
	if(!TSAVDirect::Destinations(Route.Nodes,Hosts))return Fail(TEXT("Invalid node IP."));
	for(const FString& HostIP:Hosts)
	{
		auto Target=TSAVDirect::Endpoint(*S,HostIP);
		if(!Target)return Fail(TEXT("Could not resolve node address."));
		Targets.Add(Target);
	}
	const auto Bind=TSAVDirect::Endpoint(*S,Route.Adapter);
	Socket=S->CreateSocket(NAME_DGram,TEXT("TSAV direct ArtDMX"),FNetworkProtocolTypes::IPv4);
	if(!Socket||!Bind||!Socket->SetNonBlocking(true)||!Socket->Bind(*Bind))
		return Fail(TEXT("Could not bind UDP 6454. Pick the wired adapter IP and close any other Art-Net sender or receiver on that adapter."));
	Current=Route;Sequence=0;Packets=0;Credit=0;bDark=true;Note.Reset();
	if(!SendFrame())return false;
	if(GConfig&&!FApp::IsUnattended())
	{
		GConfig->SetString(TSAVDirect::Section,TEXT("Adapter"),*Route.Adapter,GGameUserSettingsIni);
		GConfig->SetString(TSAVDirect::Section,TEXT("Nodes"),*Route.Nodes,GGameUserSettingsIni);
		GConfig->SetInt(TSAVDirect::Section,TEXT("First"),Route.First,GGameUserSettingsIni);
		GConfig->SetInt(TSAVDirect::Section,TEXT("Port"),Route.Port,GGameUserSettingsIni);
		GConfig->SetInt(TSAVDirect::Section,TEXT("Count"),Route.Count,GGameUserSettingsIni);
		GConfig->Flush(false,GGameUserSettingsIni);
	}
	return true;
}
bool UTSAVArtNetOutput::IsDark() const
{
	if(bDark)return true;
	auto* S=ATSAVLightingShow::Find(GetWorld());
	return S&&S->IsBlackout();
}
void UTSAVArtNetOutput::SetDark(bool Value)
{
	if(!Sending())return;
	bDark=Value; Credit=0; SendFrame();
}
void UTSAVArtNetOutput::BeginBlind()
{
	if(!Sending() || !HeldLive.IsEmpty())return;
	// Freeze the encoded result, including matrix cells, motion and custom gobo
	// ranges. Blackout must still work without sampling the edited fixtures.
	if(!Collect(Current,Active,EFrame::Live)){const FString Error=Active.Error;Stop(Error);return;}
	HeldLive=Active.Frames;
	if(!Collect(Current,Active,EFrame::Blackout)){const FString Error=Active.Error;Stop(Error);return;}
	HeldBlackout=Active.Frames;
}
void UTSAVArtNetOutput::EndBlind()
{
	HeldLive.Reset();
	HeldBlackout.Reset();
}
void UTSAVArtNetOutput::Stop(const FString& Reason)
{
	if(Socket)
	{
		Socket->Close();
		if(auto* S=ISocketSubsystem::Get(PLATFORM_SOCKETSUBSYSTEM))S->DestroySocket(Socket);
		Socket=nullptr;
	}
	EndBlind();
	Targets.Reset();Active={};bDark=true;Note=Reason;
}
bool UTSAVArtNetOutput::SendFrame()
{
	if (UTSAVOutputPolicy::Blocked(this,ETSAVOutput::ArtNet)) {Stop(TEXT("Private rehearsal"));return false;}
	if(!Sending())return false;
	const auto* Show=ATSAVLightingShow::Find(GetWorld());
	const bool bBlind=Show && Show->IsBlind();
	const bool bHaveSnapshot=!HeldLive.IsEmpty() && !HeldBlackout.IsEmpty();
	if(bBlind!=bHaveSnapshot)
	{
		Stop(TEXT("Blind output state changed. Check the patch before restarting."));
		return false;
	}
	const bool bBlack=IsDark();
	const EFrame Frame=bBlind ? EFrame::ValidateHeld : (bBlack ? EFrame::Blackout : EFrame::Live);
	if(!Collect(Current,Active,Frame)){const FString Error=Active.Error;Stop(Error);return false;}
	const auto& Frames=bBlind ? (bBlack ? HeldBlackout : HeldLive) : Active.Frames;
	// Art-Net 4 ArtDmx. Little-endian opcode and Port-Address, big-endian version and payload length.
	uint8 Buffer[18+512]={'A','r','t','-','N','e','t',0,0,0x50,0,14,0,0,0,0,2,0};
	if(++Sequence==0)++Sequence;
	Buffer[12]=Sequence;
	for(const auto& Pair:Frames)
	{
		const int32 Port=Current.Port+Pair.Key-Current.First;
		Buffer[14]=uint8(Port);Buffer[15]=uint8(Port>>8);
		FMemory::Memcpy(Buffer+18,Pair.Value.GetData(),512);
		for(const auto& T:Targets)
		{
			int32 Bytes=0;
			if(!Socket->SendTo(Buffer,sizeof(Buffer),Bytes,*T)||Bytes!=sizeof(Buffer))
			{
				Stop(TEXT("UDP send failed. Check your adapter and node IP, then review the patch again."));return false;
			}
			++Packets;
		}
	}
	return true;
}
void UTSAVArtNetOutput::Tick(float DeltaTime)
{
	// At most one sample per rendered frame. Never replay queued steps after a hitch.
	if(!Sending())return;
	constexpr double Interval=1./44.;
	Credit+=FMath::Max(0.f,DeltaTime);
	if(Credit<Interval)return;
	Credit=FMath::Fmod(Credit,Interval);
	SendFrame();
}
