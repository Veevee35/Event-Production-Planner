// Shared by picking and rendering. Keep unclassified legacy routes visible.
FString UTSAVCableSubsystem::Category(const FString& Profile)
{
    if(Profile==TEXT("ac")||Profile==TEXT("true1")||Profile==TEXT("pc")||Profile==TEXT("soc"))return TEXT("Power");
    if(Profile.StartsWith(TEXT("dmx")))return TEXT("DMX");
    if(Profile==TEXT("can12")||Profile.StartsWith(TEXT("sdi")))return TEXT("SDI");
    if(Profile==TEXT("hdmi")||Profile==TEXT("dp"))return TEXT("Display");
    if(Profile==TEXT("om3")||Profile==TEXT("om4")||Profile==TEXT("sm")||Profile==TEXT("opt"))return TEXT("Fiber");
    if(Profile==TEXT("xlr")||Profile.StartsWith(TEXT("aes"))||Profile.StartsWith(TEXT("nl")))return TEXT("Audio cable");
    if(Profile==TEXT("custom"))return TEXT("Custom");
    return TEXT("Data");
}

bool UTSAVCableSubsystem::HasRuns()
{
    return Sync() && !TSAVWire::List(Cable,TEXT("runs")).IsEmpty();
}
bool UTSAVCableSubsystem::IsHidden(const FString& Group)
{
    return Sync() && Hidden.Contains(Group);
}
void UTSAVCableSubsystem::Filter(const FString& Group,bool Hide)
{
    if(!Sync())return;
    if(Group.IsEmpty())Hidden.Reset();
    else if(Hide)Hidden.Add(Group);else Hidden.Remove(Group);
    TSAVWire::Values Arr;
    for(const auto& Id:Hidden)Arr.Add(MakeShared<FJsonValueString>(Id));
    Cable->SetArrayField(TEXT("hidden"),Arr);
    Focused.Reset();
    Write();
}
bool UTSAVCableSubsystem::ShowRun(const TSharedPtr<FJsonObject>& Run) const
{
    using namespace TSAVWire;
    if(Hidden.IsEmpty())return true;
    const auto& Leads=List(Run,TEXT("cables"));
    const FString Area=Text(Run,TEXT("department"));
    if(!Area.IsEmpty()&&Hidden.Contains(Area))return false;
    for(const auto& V:Leads)
    {
        const auto Id=Text(AsObj(V),TEXT("profile"));
        const FString Kind=Category(Id);
        if(Hidden.Contains(Kind)||Hidden.Contains(TEXT("profile:")+Id))continue;
        if(Area.IsEmpty())
        {
            const FString Names=Text(Run,TEXT("name"))+TEXT(" ")+Text(Child(Run,TEXT("to")),TEXT("name"));
            const FString Guess=Kind==TEXT("DMX")||Names.Contains(TEXT("light"))||Names.Contains(TEXT("DMX"))?TEXT("Lighting"):
                Kind==TEXT("Audio cable")||Names.Contains(TEXT("speaker"))||Names.Contains(TEXT("audio"))?TEXT("Audio"):
                Kind==TEXT("SDI")||Kind==TEXT("Display")||Names.Contains(TEXT("camera"))||Names.Contains(TEXT("LED"))||Names.Contains(TEXT("video"))?TEXT("Video"):
                Names.Contains(TEXT("hoist"))?TEXT("Rigging"):TEXT("General");
            if(Hidden.Contains(Guess))continue;
        }
        return true;
    }
    return Leads.IsEmpty() && !Hidden.Contains(TEXT("General"));
}

bool UTSAVCableSubsystem::PickRoute(APlayerController* Viewer)
{
    using namespace TSAVWire;
    float X,Y;
    if(!Viewer || bDrawing || !GetGameInstance()->GetSubsystem<UTSAVPlanningSubsystem>()->IsCableOverlayVisible() ||
        !Viewer->GetMousePosition(X,Y) || !Sync())return false;
    const FVector2D CursorPos(X,Y);
    TArray<Obj> Hits;
    for(const auto& V:List(Cable,TEXT("runs")))
    {
        auto Run=AsObj(V);
        if(!ShowRun(Run))continue;
        auto A=Child(Run,TEXT("from")),B=Child(Run,TEXT("to"));
        FVector First,End;
        if(!Resolve(A,First)||!Resolve(B,End))continue;
        const double H=Number(Run,TEXT("height"));
        FVector Prev=First;
        bool Hit=false;
        auto Test=[&](const FVector& Next)
        {
            FVector2D U,W;
            if(!Hit && Viewer->ProjectWorldLocationToScreen(Prev,U) && Viewer->ProjectWorldLocationToScreen(Next,W))
            {
                const auto D=W-U;
                const double T=FMath::Clamp(((CursorPos-U)|D)/FMath::Max(.001,D.SizeSquared()),0.,1.);
                Hit=(CursorPos-(U+D*T)).SizeSquared()<=49.;
            }
            Prev=Next;
        };
        if(!Yes(Run,TEXT("direct")))Test(FVector(First.X,First.Y,H*100));
        for(const auto& Bend:List(Run,TEXT("via")))Test(ReadBend(AsObj(Bend),H,A,B,First,End));
        if(!Yes(Run,TEXT("direct")))Test(FVector(End.X,End.Y,H*100));
        Test(End);
        if(Hit)Hits.Add(Run);
    }
    if(Hits.IsEmpty()){Focused.Reset();return false;}
    const int32 Current=Hits.IndexOfByPredicate([&](const Obj& R){return Text(R,TEXT("id"))==Focused;});
    const int32 Next=(Current+1)%Hits.Num();
    Focused=Text(Hits[Next],TEXT("id"));
    FocusName=FString::Printf(TEXT("%d/%d   %s"),Next+1,Hits.Num(),*Text(Hits[Next],TEXT("name")));
    return true;
}
