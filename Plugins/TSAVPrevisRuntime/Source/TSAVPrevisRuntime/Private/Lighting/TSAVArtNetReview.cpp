// Copyright TSAV. All Rights Reserved.
#include "TSAVPrevisRuntime.h"
#if !UE_BUILD_SHIPPING
#include "Lighting/TSAVArtNetOutput.h"
#include "Engine/GameInstance.h"
#include "Project/TSAVProjectSubsystem.h"
#include "Lighting/TSAVArtChannels.h"
#include "Lighting/TSAVLightingShow.h"
#include "UI/TSAVArtNetPanel.h"
#include "TSAVDMXFixture.h"
#include "Library/DMXEntityFixturePatch.h"
#include "Scene/TSAVEventBuilder.h"
#include "Containers/Ticker.h"
#include "Engine/Engine.h"
#include "Engine/GameViewportClient.h"
#include "EngineUtils.h"
#include "Misc/DelayedAutoRegister.h"
#include "Misc/ScopeExit.h"
#include "Misc/CommandLine.h"
#include "Misc/Paths.h"
#include "SocketSubsystem.h"
#include "Sockets.h"
#include "UnrealClient.h"
#include "Widgets/Layout/SBox.h"

namespace TSAVArtQA
{
	// Reserve the same port on both loopback IPs. If another console owns
	// 6454, use a dynamic port for this unattended test process only.
	int32 ReviewPort=6454;
	static bool BindReview(FSocket* Listener,FInternetAddr& Local)
	{
		Local.SetPort(6454);
		if (!Listener->Bind(Local))
		{
			Local.SetPort(0);
			if (!Listener->Bind(Local)) return false;
		}
		ReviewPort=Listener->GetPortNo();
		UE_LOG(LogTSAVPrevisRuntime,Display,TEXT("Art-Net test loopback UDP port %d"),ReviewPort);
		return ReviewPort>0 && Listener->SetNonBlocking(true);
	}
	static bool Fail(const FString& Reason)
	{
		UE_LOG(LogTSAVPrevisRuntime,Error,TEXT("TSAV_ARTNET_FAIL %s"),*Reason);return false;
	}
	static bool Verify(UWorld* World)
	{
		FString Error;
		if(!TSAVArtChannels::SelfTest(Error))return Fail(Error);
		auto* Output=World->GetSubsystem<UTSAVArtNetOutput>();
		if(!Output||Output->Sending())return Fail(TEXT("Live on launch"));
		FTSAVArtRoute Config;
		// The receiver and sender must both bind to the local loopback network.
		Config.Adapter=TEXT("127.0.0.3");Config.Nodes=TEXT("127.0.0.2");Config.Port=0x12ff;
		Output->FitPatch(Config);
		if(Config.First!=7||Config.Count!=2)return Fail(TEXT("Mapping"));
		FTSAVArtReview Preview;
		auto Bad=Config;Bad.Nodes=TEXT("255.255.255.255");
		if(Output->Review(Bad,Preview))return Fail(TEXT("Broadcast accepted"));
		Bad=Config;Bad.Port=32767;
		if(Output->Review(Bad,Preview))return Fail(TEXT("Overflow accepted"));
		if(!Output->Review(Config,Preview)||Preview.Lights.Num()!=2)return Fail(TEXT("Review ")+Preview.Error);
		ATSAVDMXFixture* Head=nullptr;
		for(const auto& Pair:Preview.Lights)if(Pair.Value.Universe==7)Head=Pair.Key.Get();
		if(!Head||!Head->GetFixturePatch()||Head->GetFixturePatch()->GetStartingChannel()!=481)return Fail(TEXT("Address"));
		const auto Set=[Head](float Value){
			FDMXNormalizedAttributeValueMap V;
			V.Map.Add(FDMXAttributeName(TEXT("Dimmer")),Value);V.Map.Add(FDMXAttributeName(TEXT("Shutter")),1.f);
			Head->ApplyAttributeValues(V,true);
		};
		Set(.5f);
		auto* S=ISocketSubsystem::Get(PLATFORM_SOCKETSUBSYSTEM);
		if(!S)return Fail(TEXT("No socket subsystem"));
		auto* Receiver=S->CreateSocket(NAME_DGram,TEXT("TSAV localhost QA"),FNetworkProtocolTypes::IPv4);
		if(!Receiver)return Fail(TEXT("No receiver"));
		ON_SCOPE_EXIT {Output->Stop();Receiver->Close();S->DestroySocket(Receiver);};
		bool bValid=false;
		auto Target=S->CreateInternetAddr(FNetworkProtocolTypes::IPv4);
		Target->SetIp(TEXT("127.0.0.2"),bValid);
		if(!bValid||!BindReview(Receiver,*Target))return Fail(TEXT("Local receiver bind"));
		TArray<uint8> LastHead;
		auto Read=[&](uint8 Sequence,int32 Dim)
		{
			int32 Mask=0;
			for(int32 I=0;I<2;++I)
			{
				uint8 Bytes[600]={};int32 Length=0;
				auto Source=S->CreateInternetAddr(FNetworkProtocolTypes::IPv4);
				if(!Receiver->Wait(ESocketWaitConditions::WaitForRead,FTimespan::FromMilliseconds(300))||
					!Receiver->RecvFrom(Bytes,600,Length,*Source)||Length!=530||Source->GetPort()!=ReviewPort||Source->ToString(false)!=Config.Adapter)return false;
				static const uint8 Header[]={'A','r','t','-','N','e','t',0,0,0x50,0,14};
				if(FMemory::Memcmp(Bytes,Header,sizeof(Header))||Bytes[12]!=Sequence||Bytes[13]!=0||Bytes[16]!=2||Bytes[17]!=0)return false;
				const int32 Address=Bytes[14]+256*Bytes[15];
				if(Address==0x12ff)
				{
					Mask|=1;constexpr int32 Offset=18+480;
					const int32 Level=256*Bytes[Offset+5]+Bytes[Offset+6];
					if(Level!=Dim||Bytes[Offset+7]!=(Dim?4:0))
					{
						UE_LOG(LogTSAVPrevisRuntime,Error,TEXT("ArtDmx U7 expected=%d received=%d shutter=%d"),Dim,Level,Bytes[Offset+7]);return false;
					}
					for(int32 J=18;J<Offset;++J)if(Bytes[J])return false;
					LastHead.Reset();LastHead.Append(Bytes+Offset,Length-Offset);
				}
				else if(Address==0x1300)Mask|=2;
			}
			return Mask==3;
		};
		if(!Output->Start(Config,Preview))return Fail(Output->Message());
		if(!Output->IsDark()||!Read(1,0))return Fail(TEXT("Initial blackout packet"));
		Output->SetDark(false);
		if(!Read(2,32768))return Fail(TEXT("Live half level"));
		Set(1); Output->Tick(.03f);
		if(!Read(3,65535))return Fail(TEXT("Live update"));
		Head->PreviewEffects.SetNum(4);
		auto& Fx=Head->PreviewEffects[3];Fx.Wave=3;Fx.Seconds=.5f;Fx.Depth=.5f;Fx.ChaseCount=2;
		Head->SetOpticsTime(.1f);Output->Tick(.025f);
		if(!Read(4,65535))return Fail(TEXT("First chase beat"));
		Head->SetOpticsTime(.6f);Output->Tick(.025f);
		if(!Read(5,32768))return Fail(TEXT("Second chase beat"));
		const auto Held=LastHead;
		auto* Show=ATSAVLightingShow::Find(World,true);
		if(!Show || Show->bNetworkOutput)return Fail(TEXT("Blind setup"));
		Show->SetBlind(true);
		Head->PreviewEffects.Reset();
		Set(.25f);
		const FName Pan(TEXT("Pan")),Dimmer(TEXT("Dimmer"));
		const float NewPan=Head->GetPreviewChannel(Pan)<.5f ? .9f : .1f;
		Show->SetProgrammer({Head},{{Pan,NewPan}});
		Output->Tick(.03f);
		if(!FMath::IsNearlyEqual(Head->GetPreviewChannel(Pan),NewPan,.0002f) || !Read(6,32768) || LastHead!=Held)
			return Fail(TEXT("Blind preview leaked"));
		Output->SetDark(true);
		if(!Read(7,0))return Fail(TEXT("Blind output blackout"));
		Output->SetDark(false);
		if(!Read(8,32768) || LastHead!=Held)return Fail(TEXT("Blind output restore"));
		Show->SetBlackout(true);Output->Tick(.03f);
		if(!Read(9,0))return Fail(TEXT("Blind console blackout"));
		Show->SetBlackout(false);Output->Tick(.03f);
		if(!Read(10,32768) || LastHead!=Held)return Fail(TEXT("Blind console restore"));
		Show->SetBlind(false);
		Head->PreviewEffects.Reset();
		Show->SetProgrammer({Head},{{Dimmer,.25f}});
		if(!Show->CaptureScene(1,TEXT("Original"),0) || !Show->Go(1))return Fail(TEXT("Blind scene setup"));
		Output->Tick(.03f);
		if(!Read(11,16384))return Fail(TEXT("Original live scene"));
		Show->SetBlind(true);
		Show->SetProgrammer({Head},{{Dimmer,.75f}});
		if(!Show->CaptureScene(1,TEXT("Updated"),2))return Fail(TEXT("Blind scene update"));
		Output->Tick(.03f);
		if(!Read(12,16384))return Fail(TEXT("Blind record leaked"));
		Show->SetBlind(false);Output->Tick(.03f);
		if(!Read(13,16384))return Fail(TEXT("Blind fade start"));
		Show->Advance(1);Output->Tick(.03f);
		if(!Read(14,32768))return Fail(TEXT("Blind fade midpoint"));
		Show->Advance(1);Output->Tick(.03f);
		if(!Read(15,49151))return Fail(TEXT("Blind fade end"));
		Output->SetDark(true);
		if(!Read(16,0))return Fail(TEXT("Blackout"));
		Output->Stop();Output->Tick(1);
		uint32 Count=0;
		if(Receiver->HasPendingData(Count)||Output->Sending()||Output->Sent()!=32)return Fail(TEXT("Stop"));
		Show->SetBlind(true);
		if(Output->Start(Config,Preview) || Receiver->HasPendingData(Count))return Fail(TEXT("Blind rearm"));
		Show->SetBlind(false);
		if(!Output->Start(Config,Preview)||!Read(1,0))return Fail(TEXT("Restart"));
		Show->SetBlind(true);
		if(!Head->SetIndividualPatchAddress(8,1))return Fail(TEXT("Repatch"));
		Output->Tick(.03f);
		if(Output->Sending()||Receiver->HasPendingData(Count)||Output->Review(Config,Preview)||!Preview.Error.Contains(TEXT("collision")))return Fail(TEXT("Collision guard ")+Preview.Error);
		Show->SetBlind(false);
		UE_LOG(LogTSAVPrevisRuntime,Display,TEXT("TSAV_ARTNET_PASS loopback=1 port=%d packets=34 chase=1 universes=2 blackout=1 dimmer16=1 shutter=1 collision=1 stop=1 blind=1 retrigger=1"),ReviewPort);
		return true;
	}
	// Run the shipped show on the normal world clock. The only destination in
	// this unattended test is the loopback listener owned by this process.
	struct FPracticeSession
	{
		FSocket* Listener=nullptr;
		double StartTime=0.;
		int32 Frames=0,PeakDimmer=0;
		TSet<int32> Moving;
		~FPracticeSession()
		{
			if(Listener)
			{
				Listener->Close();
				if(auto* S=ISocketSubsystem::Get(PLATFORM_SOCKETSUBSYSTEM))S->DestroySocket(Listener);
			}
		}
		bool Update(UWorld* W)
		{
			auto* Art=W->GetSubsystem<UTSAVArtNetOutput>();
			auto* Project=W->GetGameInstance()->GetSubsystem<UTSAVProjectSubsystem>();
			if(!Art||!Project)return Fail(TEXT("Missing practice services"));
			if(!Listener)
			{
				auto* S=ISocketSubsystem::Get(PLATFORM_SOCKETSUBSYSTEM);
				if(!S||!Project->OpenLightingPractice())return Fail(TEXT("Open shipped practice show"));
				Listener=S->CreateSocket(NAME_DGram,TEXT("Practice receiver"),FNetworkProtocolTypes::IPv4);
				bool AddressOK=false;
				auto Local=S->CreateInternetAddr(FNetworkProtocolTypes::IPv4);
				Local->SetIp(TEXT("127.0.0.2"),AddressOK);
				if(!Listener||!AddressOK||!BindReview(Listener,*Local))return Fail(TEXT("Practice listener"));
				FTSAVArtRoute Route;
				Route.Adapter=TEXT("127.0.0.3");Route.Nodes=TEXT("127.0.0.2");
				FTSAVArtReview Review;
				auto* Show=ATSAVLightingShow::Find(W);
				if(!Show||!Show->SelectStack(1)||!Show->Go(3)||!Show->SelectStack(0)||!Show->Go(2))return Fail(TEXT("Practice stack GO"));
				if(!Art->Review(Route,Review)||Review.Lights.Num()!=24)return Fail(TEXT("Practice output review ")+Review.Error);
				if(!Art->Start(Route,Review))return Fail(Art->Message());
				Art->SetDark(false);StartTime=W->GetTimeSeconds();return true;
			}
			uint32 Pending=0;
			while(Listener->HasPendingData(Pending))
			{
				uint8 Packet[600]={};int32 Length=0;
				if(!Listener->Recv(Packet,600,Length)||Length!=530||Packet[14]||Packet[15])return Fail(TEXT("Practice frame"));
				++Frames;
				// The eight moving heads occupy bytes 1-256. Sixteen RGB uplights follow.
				PeakDimmer=FMath::Max(PeakDimmer,static_cast<int32>(Packet[18+5]));
				for(int32 I=0;I<16;++I)if(Packet[18+256+I*3+2]>60)Moving.Add(I);
			}
			if(W->GetTimeSeconds()-StartTime<2.3)return true;
			if(Frames<10||Moving.Num()<3||PeakDimmer<55||!Art->Sending())
				return Fail(FString::Printf(TEXT("Practice stream frames=%d peaks=%d dimmer=%d %s"),Frames,Moving.Num(),PeakDimmer,*Art->Message()));
			if(!Project->OpenLightingPractice()||Art->Sending())return Fail(TEXT("Output did not stop on project change"));
			UE_LOG(LogTSAVPrevisRuntime,Display,TEXT("TSAV_ART_SESSION_PASS frames=%d chaseLights=%d peakDimmer=%d disarmed=1"),Frames,Moving.Num(),PeakDimmer);
			return false;
		}
	};
	static FDelayedAutoRegisterHelper Check(EDelayedRegisterRunPhase::EndOfEngineInit,[]{
		if(!GIsEditor && FApp::IsUnattended() && FParse::Param(FCommandLine::Get(),TEXT("TSAVArtSessionQA")))
		{
			FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([Session=MakeShared<FPracticeSession>()](float){
				auto* W=GEngine&&GEngine->GameViewport?GEngine->GameViewport->GetWorld():nullptr;
				if(!W||!W->HasBegunPlay()||!W->GetFirstPlayerController())return true;
				if(Session->Update(W))return true;
				FPlatformMisc::RequestExit(false);return false;
			}));
			return;
		}
		const bool bPanel=FParse::Param(FCommandLine::Get(),TEXT("TSAVArtPanelQA"));
		if(GIsEditor||!FApp::IsUnattended()||(!bPanel&&!FParse::Param(FCommandLine::Get(),TEXT("TSAVArtNetQA"))))return;
		FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([bPanel,Step=0](float)mutable
		{
			auto* W=GEngine&&GEngine->GameViewport?GEngine->GameViewport->GetWorld():nullptr;
			if(!W||!W->HasBegunPlay()||!W->GetFirstPlayerController()||FScreenshotRequest::IsScreenshotRequested())return true;
			if(Step==0)
			{
				FTSAVEventOptions O;O.bAdvanced=true;O.Guests=80;O.bAudio=false;O.bVideo=false;
				if(bPanel){O.Rig.bPerimeter=true;O.Rig.UplightCount=12;}
				else{O.Rig.Front=2;O.Rig.Rear=0;O.Rig.StartUniverse=7;O.Rig.StartAddress=481;}
				FTSAVEventLayout Layout;FString Err;
				if(!FTSAVEventBuilder::Build(W,O,Layout,Err)){Fail(Err);FPlatformMisc::RequestExit(false);return false;}
				if(!bPanel){Verify(W);FPlatformMisc::RequestExit(false);return false;}
				GEngine->GameViewport->AddViewportWidgetContent(SNew(SBox).HAlign(HAlign_Center).VAlign(VAlign_Center)
					[SNew(SBox).WidthOverride(965).HeightOverride(695)[TSAVArtNet::PanelContent(W)]],400);
			}
			if(Step==18)FScreenshotRequest::RequestScreenshot(FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir()/TEXT("ArtNet.png")),true,false);
			if(++Step<24)return true;
			UE_LOG(LogTSAVPrevisRuntime,Display,TEXT("TSAV_ART_PANEL_PASS"));FPlatformMisc::RequestExit(false);return false;
		}));
	});
}
#endif
