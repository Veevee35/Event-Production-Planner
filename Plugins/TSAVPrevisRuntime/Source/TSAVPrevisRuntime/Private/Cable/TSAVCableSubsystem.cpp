// Copyright TSAV. All Rights Reserved.
#include "Cable/TSAVCableSubsystem.h"
#include "Interaction/TSAVCommandSubsystem.h"
#include "Core/TSAVUnits.h"
#include "Project/TSAVPlanningSubsystem.h"
#include "Project/TSAVProjectSubsystem.h"
#include "Interaction/TSAVSceneObjectComponent.h"
#include "Scene/TSAVEventBuilder.h"
#include "Video/TSAVProjection.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Components/LineBatchComponent.h"
#include "Serialization/JsonSerializer.h"

#include "TSAVCableData.h"
#include "GameFramework/PlayerController.h"
#include "TSAVCableFilters.inl"

const TArray<FTSAVWirePreset>& UTSAVCableSubsystem::Presets()
{
    static const TArray<FTSAVWirePreset> Profiles={
        {TEXT("cat6"),TEXT("Data  /  Cat6 - Dante, sACN"),TEXT("RJ45"),TEXT("#45d9c7")},
        {TEXT("cat5"),TEXT("Data  /  Cat5e"),TEXT("RJ45"),TEXT("#45d9c7")},
        {TEXT("loom"),TEXT("Data  /  Multi-Cat trunk"),TEXT("Multi-Cat"),TEXT("#00b5a5")},
        {TEXT("nova5"),TEXT("Data  /  LED 5G Cat6A"),TEXT("Cat6A S/FTP"),TEXT("#36dcca")},
        {TEXT("nova"),TEXT("Data  /  LED panel"),TEXT("etherCON"),TEXT("#36dcca")},
        {TEXT("opt"),TEXT("Fiber  /  LED transport"),TEXT("Optical trunk"),TEXT("#56e1ff")},
        {TEXT("dmx"),TEXT("Lighting  /  DMX 5 pin"),TEXT("XLR 5"),TEXT("#ce91ff")},
        {TEXT("dmx3"),TEXT("Lighting  /  DMX 3 pin"),TEXT("XLR 3"),TEXT("#c88bff")},
        {TEXT("true1"),TEXT("Power  /  TRUE1"),TEXT("TRUE1"),TEXT("#ffb253")},
        {TEXT("pc"),TEXT("Power  /  powerCON"),TEXT("powerCON"),TEXT("#ff9955")},
        {TEXT("ac"),TEXT("Power  /  Edison"),TEXT("Edison"),TEXT("#ffd358")},
        {TEXT("soc"),TEXT("Power  /  Socapex"),TEXT("Socapex 19"),TEXT("#f78838")},
        {TEXT("xlr"),TEXT("Audio  /  Analog XLR"),TEXT("XLR 3"),TEXT("#6fdf95")},
        {TEXT("nl4"),TEXT("Audio  /  Speaker NL4"),TEXT("NL4"),TEXT("#6fdf95")},
        {TEXT("nl8"),TEXT("Audio  /  Speaker NL8"),TEXT("NL8"),TEXT("#6fdf95")},
        {TEXT("aes3"),TEXT("Audio  /  AES3"),TEXT("XLR 3"),TEXT("#6fdf95")},
        {TEXT("aes50"),TEXT("Audio  /  AES50"),TEXT("etherCON"),TEXT("#6fdf95")},
        {TEXT("sdi12"),TEXT("Video  /  12G-SDI 4794R"),TEXT("BNC"),TEXT("#75b7ff")},
        {TEXT("sdi6"),TEXT("Video  /  6G-SDI 4794R"),TEXT("BNC"),TEXT("#75b7ff")},
        {TEXT("sdi3"),TEXT("Video  /  3G-SDI 1694A"),TEXT("BNC"),TEXT("#75b7ff")},
        {TEXT("sdi3b"),TEXT("Video  /  3G-SDI 4794R"),TEXT("BNC"),TEXT("#75b7ff")},
        {TEXT("sdihd"),TEXT("Video  /  HD-SDI 1694A"),TEXT("BNC"),TEXT("#75b7ff")},
        {TEXT("can12"),TEXT("Video  /  12G-SDI Canare"),TEXT("BNC"),TEXT("#75b7ff")},
        {TEXT("hdmi"),TEXT("Video  /  HDMI"),TEXT("HDMI A"),TEXT("#75b7ff")},
        {TEXT("dp"),TEXT("Video  /  DisplayPort"),TEXT("DisplayPort"),TEXT("#75b7ff")},
        {TEXT("om3"),TEXT("Fiber  /  OM3"),TEXT("LC duplex"),TEXT("#56e1ff")},
        {TEXT("om4"),TEXT("Fiber  /  OM4"),TEXT("LC duplex"),TEXT("#56e1ff")},
        {TEXT("sm"),TEXT("Fiber  /  Single-mode"),TEXT("LC duplex"),TEXT("#56e1ff")},
        {TEXT("usb"),TEXT("Data  /  USB-C"),TEXT("USB-C"),TEXT("#45d9c7")},
        {TEXT("custom"),TEXT("Custom signal and cable"),TEXT("Custom"),TEXT("#ff92ca")}
    };
    return Profiles;
}
const FTSAVWirePreset& UTSAVCableSubsystem::Profile() const {return Presets()[PresetIndex];}
void UTSAVCableSubsystem::Choose(int32 Index)
{
    if(!Presets().IsValidIndex(Index))return;
    PresetIndex=Index;Limit=Amps=Weight=0;FromPort.Reset();ToPort.Reset();Chain=TSAVWire::Id();
    WireName=Profile().Connector;Signal=TEXT("Custom");++Serial;
}
FString UTSAVCableSubsystem::NameOf(AActor* Device)
{
    if(!IsValid(Device))return TEXT("No object selected");
    auto* Tag=Device->FindComponentByClass<UTSAVSceneObjectComponent>();
    return Tag&&!Tag->DisplayName.IsEmpty()?Tag->DisplayName.ToString():Device->GetName();
}
bool UTSAVCableSubsystem::Sync()
{
    auto* Doc=GetGameInstance()->GetSubsystem<UTSAVProjectSubsystem>();
    if(!Doc)return false;
    if(Session==Doc->PlanSession && Version==Doc->PlanRevision && Cable)return true;
    if(Session!=Doc->PlanSession)
    {
        Cancel();Added.Reset();LastLength=0;Note.Reset();Session=Doc->PlanSession;
    }
    Plan.Reset();Cable.Reset();Objects.Reset();ScannedFrame=MAX_uint64;
    if(Doc->PlanJson.IsEmpty())Plan=MakeShared<FJsonObject>();
    else if(!FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Doc->PlanJson),Plan)||!Plan)
    {Note=TEXT("Cannot read this event's plan. Reopen the saved event.");return false;}
    Cable=TSAVWire::Ensure(TSAVWire::Ensure(Plan,TEXT("state")),TEXT("cable"));
    Hidden.Reset();Focused.Reset();
    for(const auto& V:TSAVWire::List(Cable,TEXT("hidden")))
    {
        FString Group;
        if(V&&V->TryGetString(Group))Hidden.Add(Group);
    }
    Version=Doc->PlanRevision;++Serial;
    return true;
}
bool UTSAVCableSubsystem::Write()
{
    auto* Doc=GetGameInstance()->GetSubsystem<UTSAVProjectSubsystem>();
    if(auto* Cmd=GetGameInstance()->GetSubsystem<UTSAVCommandSubsystem>();Cmd && Cmd->ShowLocked())
    {Version=-1;Note=TEXT("Show locked. Ask the administrator to unlock design edits.");return false;}
    if(!Doc || Doc->PlanSession!=Session || Doc->PlanRevision!=Version || !Plan)return false;
    FString Body;
    if(!FJsonSerializer::Serialize(Plan.ToSharedRef(),TJsonWriterFactory<TCHAR,TCondensedJsonPrintPolicy<TCHAR>>::Create(&Body))||FTCHARToUTF8(*Body).Length()>95*1024*1024)
    {
        Note=TEXT("Plan size limit reached. Change was not saved.");Version=-1;return false;
    }
    Doc->PlanJson=MoveTemp(Body);Version=++Doc->PlanRevision;Doc->MarkDirty();++Serial;
    GetGameInstance()->GetSubsystem<UTSAVPlanningSubsystem>()->CablesChanged();
    return true;
}
AActor* UTSAVCableSubsystem::Find(const FString& Id)
{
    if(auto* Found=Objects.Find(Id); Found && Found->IsValid())return Found->Get();
    // Orphaned route endpoints should not trigger a scene scan for every link.
    if(ScannedFrame==GFrameCounter)return nullptr;
    ScannedFrame=GFrameCounter;
    Objects.Reset();
    for(TActorIterator<AActor> It(GetWorld());It;++It)
    {
        const FString K=TSAVWire::Key(*It);
        if(!K.IsEmpty())Objects.Add(K,*It);
    }
    return Objects.FindRef(Id).Get();
}
bool UTSAVCableSubsystem::Resolve(const TSharedPtr<FJsonObject>& End,FVector& Out)
{
    using namespace TSAVWire;
    if(!End)return false;
    FString Id=Text(End,TEXT("id"));
    if(Id.IsEmpty()){Out=ReadPt(End);return true;}
    FString Base,Suffix;Id.Split(TEXT(" / "),&Base,&Suffix);
    auto* A=Find(Base.IsEmpty()?Id:Base);
    if(!A)return false;
    Out=Origin(A);
    if(auto* Screen=Cast<ATSAVProjection>(A);Screen&&Suffix==TEXT("lens"))Out=Screen->LensWorld();
    if(Suffix.StartsWith(TEXT("Motor ")))
    {
        TArray<FVector> Points;
        MotorPoints(A,Points);
        const int32 Index=FCString::Atoi(*Suffix.Mid(6))-1;
        if(!Points.IsValidIndex(Index))return false;
        Out=Points[Index];
    }
    else if(!Suffix.IsEmpty()&&Suffix!=TEXT("lens"))Out=ReadPt(End);
    Out+=Heading(A).RotateVector(Offset(End));
    return !Out.ContainsNaN();
}
void UTSAVCableSubsystem::ConnectPort(AActor* A,const FString& Label,const FString& Type,const FString& Direction)
{
    using namespace TSAVWire;
    const FString Device=Key(A),Name=Safe(Label),Kind=Safe(Type);
    if(!Sync())return;
    if(Device.IsEmpty()||Name.IsEmpty()||Kind.IsEmpty()){Note=TEXT("Choose an object and enter a connector name and type.");return;}
    Values PortsList=List(Cable,TEXT("ports"));
    for(auto& V:PortsList)
    {
        auto P=AsObj(V);
        if(Text(P,TEXT("deviceId"))==Device&&Text(P,TEXT("name")).Equals(Name,ESearchCase::IgnoreCase))
        {Note=TEXT("Choose a unique port name for this object.");return;}
    }
    auto P=MakeShared<FJsonObject>();
    P->SetStringField(TEXT("deviceId"),Device);P->SetStringField(TEXT("id"),Id());P->SetStringField(TEXT("name"),Name);
    P->SetStringField(TEXT("type"),Kind);P->SetStringField(TEXT("direction"),Direction);
    PortsList.Add(Wrap(P));Cable->SetArrayField(TEXT("ports"),PortsList);
    if(Write()){Note=Name+TEXT(" added to ")+NameOf(A);if(Direction!=TEXT("in"))FromPort=Name;}
}
void UTSAVCableSubsystem::RemovePort(const FString& PortId)
{
    using namespace TSAVWire;
    if(!Sync()||PortId.IsEmpty())return;
    for(const auto& Run:List(Cable,TEXT("runs")))for(const auto& V:List(AsObj(Run),TEXT("cables")))
        if(Text(AsObj(V),TEXT("fromPortId"))==PortId || Text(AsObj(V),TEXT("toPortId"))==PortId)
        {Note=TEXT("Disconnect this port in Cable paths before removing it.");return;}
    Values Arr=List(Cable,TEXT("ports"));
    if(Arr.RemoveAll([&](const auto& V){return Text(AsObj(V),TEXT("id"))==PortId;}))
    {Cable->SetArrayField(TEXT("ports"),Arr);if(Write())Note=TEXT("Port removed.");}
}
TArray<TPair<FString,FString>> UTSAVCableSubsystem::Outputs(AActor* A)
{
    using namespace TSAVWire;
    TArray<TPair<FString,FString>> Result;
    if(!Sync()||!IsValid(A))return Result;
    const FString Device=Key(A);
    for(auto& V:List(Cable,TEXT("ports")))
    {
        auto P=AsObj(V);
        if(Text(P,TEXT("deviceId"))==Device&&Text(P,TEXT("direction"))!=TEXT("in"))
            Result.Emplace(Text(P,TEXT("name")),Text(P,TEXT("type")));
    }
    return Result;
}
FString UTSAVCableSubsystem::Ports(AActor* A)
{
    using namespace TSAVWire;
    if(!Sync()||!IsValid(A))return TEXT("Pick a device in the room first.");
    FString Summary;
    for(auto& V:List(Cable,TEXT("ports")))
    {
        auto P=AsObj(V);if(Text(P,TEXT("deviceId"))!=Key(A))continue;
        Summary+=FString::Printf(TEXT("%s   /   %s   (%s)\n"),*Text(P,TEXT("name")),*Text(P,TEXT("type")),*Text(P,TEXT("direction")));
    }
    return Summary.IsEmpty()?TEXT("No ports yet. A route can create the ports automatically."):Summary.TrimEnd();
}
void UTSAVCableSubsystem::Start(AActor* From)
{
    if(!Sync())return;
    Cancel();bDrawing=true;Chain=TSAVWire::Id();Note.Reset();++Serial;
    if(!TSAVWire::Key(From).IsEmpty())
    {
        Head=From;HeadHit=TSAVWire::Origin(From);
        if(auto* Scenery=Cast<ATSAVEventScenery>(From);Scenery && Scenery->GetSettings().Kind==ETSAVEventPiece::ControlDesk)
            HeadHit.Z+=76;
    }
}
void UTSAVCableSubsystem::Cancel()
{
    bDrawing=false;bHover=false;Head.Reset();Bends.Reset();Highlight.Reset();++Serial;
}
void UTSAVCableSubsystem::Finish(){Cancel();Note=TEXT("Routing finished. Placed links remain in this event.");}
void UTSAVCableSubsystem::Back()
{
    using namespace TSAVWire;
    if(!Sync())return;
    if(Bends.Num()){Bends.Pop();++Serial;return;}
    Values Runs=List(Cable,TEXT("runs"));
    while(Added.Num())
    {
        FString Last=Added.Pop();
        const int32 At=Runs.IndexOfByPredicate([&](const auto& V){return Text(AsObj(V),TEXT("id"))==Last;});
        if(At==INDEX_NONE)continue;
        auto Run=AsObj(Runs[At]);
        auto StartPt=Child(Run,TEXT("from"));
        AActor* Earlier=Find(Text(StartPt,TEXT("id")));
        FVector P;
        if(bDrawing&&Earlier&&Resolve(StartPt,P)){Head=Earlier;HeadHit=P;}
        Runs.RemoveAt(At);
        Cable->SetArrayField(TEXT("runs"),Runs);
        Cable->SetStringField(TEXT("activeId"),Runs.Num()?Text(AsObj(Runs.Last()),TEXT("id")):FString());
        if(Write()){Note=TEXT("Removed last 3D link. Connector definitions were kept.");LastLength=0;}
        return;
    }
    Note=TEXT("No more 3D links to undo in this session.");
}
void UTSAVCableSubsystem::Hover(AActor* A,FVector P)
{
    if(P.ContainsNaN()){bHover=false;return;}
    Highlight=A;Cursor=P;bHover=true;
}
double UTSAVCableSubsystem::DistanceTo(FVector P) const
{
    if(!Head.IsValid())return 0;
    double Cm=0;FVector Prev=HeadHit;
    if(bFloor){FVector Ground=Prev;Ground.Z=0;Cm+=FVector::Dist(Prev,Ground);Prev=Ground;}
    for(const auto& Bend:Bends){Cm+=FVector::Dist(Prev,Bend);Prev=Bend;}
    if(bFloor){Cm+=FMath::Abs(P.Z);P.Z=0;}
    return (Cm+FVector::Dist(Prev,P))*.01;
}
FString UTSAVCableSubsystem::Stats()
{
    if(!Sync())return Note;
    return FString::Printf(TEXT("%d links   /   %d connectors   /   %d bends in progress"),TSAVWire::List(Cable,TEXT("runs")).Num(),TSAVWire::List(Cable,TEXT("ports")).Num(),Bends.Num());
}
FString UTSAVCableSubsystem::ViewportStatus() const
{
    if(!Head.IsValid())return TEXT("Cable mode   |   Click the first device   |   Esc to exit");
    const double M=bHover?DistanceTo(Cursor)*(1+Slack*.01)+2*Loop:LastLength;
    const FString Status=Highlight.IsValid()?NameOf(Highlight.Get()).Left(20):TEXT("Next device");
    return FString::Printf(TEXT("%s   >   %s   |   %s%s   |   Shift + click bend   |   Enter finish"),
        *FString(Profile().Connector).Left(10),*Status,*TSAVUnits::Length(M*100,1),Limit>0&&M>Limit?TEXT(" OVER"):TEXT(""));
}
FString UTSAVCableSubsystem::Describe() const
{
    if(!bDrawing && LastLength>0 && Note.StartsWith(TEXT("Link added with slack")))
        return TSAVUnits::Length(LastLength*100,1)+TEXT("   ")+Note;
    if(!bDrawing)return Note.IsEmpty()?TEXT("Choose a cable, then click Start to pick objects in the room."):Note;
    if(!Head.IsValid())return TEXT("Routing is on. Click your first device in the 3D room.");
    const double M=bHover?DistanceTo(Cursor)*(1+Slack*.01)+2*Loop:LastLength;
    return FString::Printf(TEXT("From %s   >   %s     %s%s\n%s"),
        *NameOf(Head.Get()),Highlight.IsValid()?*NameOf(Highlight.Get()):TEXT("next point"),*TSAVUnits::Length(M*100,1),
        Limit>0&&M>Limit?TEXT("   OVER LIMIT"):TEXT(""),*Note);
}

void UTSAVCableSubsystem::Click(AActor* A,FVector P,bool Force)
{
    using namespace TSAVWire;
    if(!Sync()||!bDrawing||P.ContainsNaN())return;
    if(Force||Key(A).IsEmpty())
    {
        if(!Head.IsValid()){Note=TEXT("Click a device first.");return;}
        if(Bends.Num()>=256){Note=TEXT("Limit of 256 bends per link.");return;}
        if(bFloor)P.Z=0;
        Bends.Add(P);Note=TEXT("Bend added. Click the next object.");++Serial;return;
    }
    if(!Head.IsValid()){Head=A;HeadHit=P;Note=TEXT("Pick the next device.");return;}
    if(A==Head.Get()){Note=TEXT("Choose a different device or Shift-click to add a bend.");return;}
    auto PortsList=List(Cable,TEXT("ports"));
    auto Line=MakeShared<FJsonObject>();
    const FString Kind=FCString::Strcmp(Profile().Id,TEXT("custom"))==0?Safe(WireName):Profile().Connector;
    const bool Custom=FCString::Strcmp(Profile().Id,TEXT("custom"))==0;
    if(Kind.IsEmpty()||(Custom&&Safe(Signal).IsEmpty())){Note=TEXT("Enter a cable and signal name for Custom.");return;}
    TSet<FString> Taken;
    for(const auto& Value:List(Cable,TEXT("runs")))
        for(const auto& Entry:List(AsObj(Value),TEXT("cables")))
        {
            Taken.Add(Text(AsObj(Entry),TEXT("fromPortId")));
            Taken.Add(Text(AsObj(Entry),TEXT("toPortId")));
        }
    auto End=[&](AActor* Device,FVector& Pos,bool Out)->Obj
    {
        const FString DeviceKey=Key(Device);
        const FString Explicit=Safe(Out?FromPort:ToPort);
        const FString Name=Explicit.IsEmpty()?Kind+(Out?TEXT(" Out"):TEXT(" In")):Explicit;
        Obj Port;
        for(auto& V:PortsList)
        {
            auto Item=AsObj(V);
            if(Text(Item,TEXT("deviceId"))==DeviceKey && Text(Item,TEXT("name")).Equals(Name,ESearchCase::IgnoreCase))
            {Port=Item;break;}
        }
        // Use an existing free matching socket before creating a default. An
        // occupied default is retained for the planner's connection conflict check.
        if(Explicit.IsEmpty()&&(!Port||Taken.Contains(Text(Port,TEXT("id")))))
        {
            for(const auto& V:PortsList)
            {
                auto Item=AsObj(V);
                if(Text(Item,TEXT("deviceId"))==DeviceKey&&Text(Item,TEXT("type")).Equals(Kind,ESearchCase::IgnoreCase)
                   && Text(Item,TEXT("direction"))!=(Out?TEXT("in"):TEXT("out"))&&!Taken.Contains(Text(Item,TEXT("id"))))
                {Port=Item;break;}
            }
        }
        if(Port && Text(Port,TEXT("direction"))==(Out?TEXT("in"):TEXT("out")))
        {Note=Name+TEXT(" has the wrong direction. Change the port name.");return nullptr;}
        if(!Port)
        {
            Port=MakeShared<FJsonObject>();PortsList.Add(Wrap(Port));
            Port->SetStringField(TEXT("name"),Name);Port->SetStringField(TEXT("id"),Id());
            Port->SetStringField(TEXT("type"),Kind);Port->SetStringField(TEXT("direction"),Out?TEXT("out"):TEXT("in"));
            Port->SetStringField(TEXT("deviceId"),DeviceKey);
        }
        const FVector Delta=Port->HasField(TEXT("dx"))?Offset(Port):Heading(Device).UnrotateVector(Pos-Origin(Device));
        if(!Port->HasField(TEXT("dx")))SetOffset(Port,Delta);
        Pos=Origin(Device)+Heading(Device).RotateVector(Delta);
        auto Node=Pt(Pos);Node->SetStringField(TEXT("name"),NameOf(Device));
        Node->SetStringField(TEXT("id"),DeviceKey);SetOffset(Node,Delta);
        Line->SetStringField(Out?TEXT("fromPort"):TEXT("toPort"),Text(Port,TEXT("name")));
        Line->SetStringField(Out?TEXT("fromPortId"):TEXT("toPortId"),Text(Port,TEXT("id")));
        return Node;
    };
    auto From=End(Head.Get(),HeadHit,true);
    auto To=From?End(A,P,false):nullptr;
    if(!From||!To)return;
    const double M=DistanceTo(P);
    if(M<.0001){Note=TEXT("Choose distinct points.");return;}
    auto Runs=List(Cable,TEXT("runs"));
    auto Run=MakeShared<FJsonObject>();
    const FString RunId=Id();
    Run->SetStringField(TEXT("id"),RunId);
    Run->SetStringField(TEXT("name"),NameOf(Head.Get())+TEXT(" to ")+NameOf(A));
    Run->SetStringField(TEXT("color"),Profile().Color);
    Run->SetObjectField(TEXT("from"),From);Run->SetObjectField(TEXT("to"),To);
    Run->SetNumberField(TEXT("slack"),Slack);Run->SetNumberField(TEXT("loop"),Loop);
    Run->SetBoolField(TEXT("direct"),!bFloor);Run->SetNumberField(TEXT("height"),0);
    Values Via;for(const auto& Bend:Bends)Via.Add(Wrap(Pt(Bend)));
    Run->SetArrayField(TEXT("via"),Via);
    Line->SetStringField(TEXT("profile"),Profile().Id);
    Line->SetNumberField(TEXT("qty"),1);
    if(Custom){Line->SetStringField(TEXT("media"),Kind);Line->SetStringField(TEXT("signal"),Safe(Signal));}
    if(Limit>0)Line->SetNumberField(TEXT("limit"),Limit);
    if(Weight>0)Line->SetNumberField(TEXT("kgPerM"),Weight);
    if(Amps>0)Line->SetNumberField(TEXT("maxAmps"),Amps);
    if(bDaisy&&FString(Profile().Id).StartsWith(TEXT("dmx")))Line->SetStringField(TEXT("channel"),TEXT("DMX-")+Chain.Left(10));
    Run->SetArrayField(TEXT("cables"),Values{Wrap(Line)});
    Runs.Add(Wrap(Run));Cable->SetArrayField(TEXT("runs"),Runs);
    Cable->SetArrayField(TEXT("ports"),PortsList);Cable->SetStringField(TEXT("activeId"),RunId);
    if(!Write())return;
    Added.Add(RunId);LastLength=M*(1+Slack*.01)+2*Loop;
    Note=Limit>0&&LastLength>Limit?TEXT("Link added with slack and loops. Over the entered limit."):TEXT("Link added with slack and loops.");
    if(!bDaisy){Cancel();return;}
    FromPort.Reset();ToPort.Reset();Bends.Reset();Head=A;HeadHit=P;bHover=false;Highlight.Reset();
}
void UTSAVCableSubsystem::Render(bool Visible)
{
    using namespace TSAVWire;
    if(!Sync()||(!Visible&&!bDrawing)||!FApp::CanEverRender())return;
    auto* Lines=GetWorld()->GetLineBatcher(UWorld::ELineBatcherType::Foreground);
    if(!Lines)return;
    int32 Budget=131072;
    auto Trace=[&](FVector Start,FVector End,const FLinearColor& Color,float Size)
    {
        if(--Budget<0||Start.Equals(End,.001)||Start.ContainsNaN()||End.ContainsNaN())return;
        Lines->DrawLine(Start,End,Color,SDPG_Foreground,Size);
    };
    // Hiding saved paths also hides them while routing. Only the unfinished lead remains visible.
    if(Visible)
    {
        // Read actual actor transforms every frame. The wire follows moves and undo even
        // while the planner is closed. Only the editable route data is persisted.
        const auto& Runs=List(Cable,TEXT("runs"));
        const FString Active=Focused.IsEmpty()?Text(Cable,TEXT("activeId")):Focused;
        int32 Selected=INDEX_NONE;
        for(int32 I=0; I<Runs.Num() || (I==Runs.Num() && Selected>=0); ++I)
        {
            if(Budget<=0)break;
            auto Run=AsObj(Runs[I==Runs.Num()?Selected:I]);
            if(!ShowRun(Run))continue;
            if(I<Runs.Num() && !Active.IsEmpty() && Text(Run,TEXT("id"))==Active){Selected=I;continue;}
            FVector Start=FVector::ZeroVector,End=FVector::ZeroVector;
            const auto From=Child(Run,TEXT("from")),To=Child(Run,TEXT("to"));
            if(!Resolve(From,Start)||!Resolve(To,End))continue;
            const FVector First=Start;
            const auto Hue=Text(Run,TEXT("color"));
            FLinearColor Color=Hue.Len()==7?FLinearColor::FromSRGBColor(FColor::FromHex(Hue)):FLinearColor(.1f,.8f,.9f);
            const bool Direct=Yes(Run,TEXT("direct"));
            const double H=Number(Run,TEXT("height"));
            const bool Focus=I==Runs.Num();
            Lines->DrawPoint(Start,Color,Focus?11.f:7.f,SDPG_Foreground);
            Lines->DrawPoint(End,Color,Focus?11.f:7.f,SDPG_Foreground);
            auto Next=[&](const FVector& Pos){Trace(Start,Pos,FLinearColor(.007f,.016f,.025f),Focus?7.f:5.f);Trace(Start,Pos,Color,Focus?5.f:3.5f);Start=Pos;};
            if(!Direct)Next(FVector(Start.X,Start.Y,H*100));
            for(auto& V:List(Run,TEXT("via")))if(Budget>0)Next(ReadBend(AsObj(V),H,From,To,First,End));
            if(!Direct)Next(FVector(End.X,End.Y,H*100));
            Next(End);
        }
    }
    if(!bDrawing)return;
    const FLinearColor Preview=FLinearColor::FromSRGBColor(FColor::FromHex(Profile().Color));
    if(bHover)Lines->DrawPoint(Cursor,Highlight.IsValid()?FLinearColor::Green:Preview,11,SDPG_Foreground);
    if(!Head.IsValid())return;
    FVector Prev=HeadHit;
    Lines->DrawPoint(Prev,Preview,12,SDPG_Foreground);
    auto Step=[&](const FVector& Spot){Trace(Prev,Spot,Preview,4.5f);Prev=Spot;};
    if(bFloor)Step(FVector(Prev.X,Prev.Y,0));
    for(auto& Bend:Bends){Step(Bend);Lines->DrawPoint(Bend,Preview,8,SDPG_Foreground);}
    if(bHover){if(bFloor)Step(FVector(Cursor.X,Cursor.Y,0));Step(Cursor);}
}
