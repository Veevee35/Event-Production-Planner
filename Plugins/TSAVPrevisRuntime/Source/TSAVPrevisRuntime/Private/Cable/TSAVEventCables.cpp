// Copyright TSAV. All Rights Reserved.
#include "Cable/TSAVCableSubsystem.h"
#include "TSAVCableData.h"
#include "TSAVNovaStar.inl"
#include "EngineUtils.h"
#include "Audio/TSAVAudio.h"
#include "Engine/GameInstance.h"
#include "Library/DMXEntityFixturePatch.h"
#include "Project/TSAVProjectSubsystem.h"
#include "ProceduralMeshComponent.h"
#include "TSAVDMXFixture.h"
#include "TSAVLEDWall.h"
#include "TSAVVideoSwitcher.h"
#include "Video/TSAVCameraActor.h"
#include "Video/TSAVConfidenceMonitor.h"
#include "Misc/ComparisonUtility.h"
#include "Video/TSAVProjection.h"
#include "Algo/Reverse.h"

namespace TSAVWire
{
    // Endpoints use the same actor-local offsets as hand-drawn 3D routes.
    // Unplaced distribution and processing equipment stays a named, editable
    // floor point. It must not create phantom inventory or assign a breaker.
    struct FSocketPoint
    {
        FString Device,Name;
        FVector P,Local=FVector::ZeroVector;
        enum class EDrop { None, Camera, Monitor };
        EDrop Drop=EDrop::None;
        double CrossbarY=0.;

        static FSocketPoint At(AActor* A,double Height=0)
        {
            const FVector Delta(0,0,Height);
            return {Key(A),UTSAVCableSubsystem::NameOf(A),Origin(A)+Delta,Delta};
        }
        static FSocketPoint Free(const TCHAR* Name,FVector P){return {FString(),Name,P};}

        // Bind the bends on a camera crossbar, its vertical drop and the
        // first floor turn. The other coordinates remain on the FOH/SR path.
        void BindDrop(const Values& Via,bool From) const
        {
            if(Drop==EDrop::None)return;
            int32 Index=0;
            auto Bind=[&](bool X,bool Y,bool Z)
            {
                if(!Via.IsValidIndex(Index))return;
                auto Bend=AsObj(From?Via[Index]:Via.Last(Index));
                ++Index;
                Bend->SetStringField(TEXT("follow"),Device);
                if(X)Bend->SetNumberField(TEXT("dx"),0.);
                if(Y)Bend->SetNumberField(TEXT("dy"),CrossbarY*.01);
                if(Z)Bend->SetNumberField(TEXT("dz"),0.);
            };
            if(!FMath::IsNearlyZero(CrossbarY,.0001))Bind(true,true,true);
            Bind(true,true,false);
            Bind(Drop==EDrop::Monitor,Drop==EDrop::Camera,false);
        }
    };

    // Each leg is drawn along one world axis. Coalesce forward straight
    // segments so cable crews only see bends that change direction.
    struct FPath
    {
        TArray<FVector> Points;
        explicit FPath(const FSocketPoint& Start){Points.Add(Start.P);}
        void Add(FVector P)
        {
            if(P.Equals(Points.Last(),.0001))return;
            if(Points.Num()>1)
            {
                const FVector A=Points.Last()-Points.Last(1),B=P-Points.Last();
                if((A.GetSafeNormal()-B.GetSafeNormal()).IsNearlyZero(.000001))Points.Pop();
            }
            Points.Add(P);
        }
        void X(double V){FVector P=Points.Last();P.X=V;Add(P);}
        void Y(double V){FVector P=Points.Last();P.Y=V;Add(P);}
        void Z(double V){FVector P=Points.Last();P.Z=V;Add(P);}

        // Keep the movable and fixed turns distinct when the camera and
        // desk initially line up. Moving the riser may separate them later.
        void ToDesk(const FSocketPoint& End)
        {
            Z(0);
            Points.Add(FVector(End.P.X,Points.Last().Y,0));
            Points.Add(FVector(End.P.X,End.P.Y,0));
            Z(End.P.Z);
        }
    };

    struct FPreRuns
    {
        Values Runs,Ports;
        TMap<FString,int32> SocketCounts;
        FSocketPoint Desk,Supply;
        const TArray<FVector>& CameraCenters;
        double Upstage,Rear,StageRight,StageLeft;
        FString Department,WallId;
        bool bPanel=false;
        TMap<FString,Obj> WallPlans;
        bool bRejectedPlan=false;

        FPreRuns(ATSAVEventScenery* Control,const FTSAVEventLayout& L)
            : CameraCenters(L.CameraPositions)
        {
            // +X is upstage. The audience faces +X, so stage right is -Y.
            // Stay just inside the venue on both the floor and overhead.
            Upstage=L.StageDepthCm*.5+L.UpstageCm-8;
            Rear=Upstage-L.RoomDepthCm+16;
            StageRight=-L.RoomWidthCm*.5+8; StageLeft=-StageRight;
            Desk=Control?FSocketPoint::At(Control,76):FSocketPoint::Free(TEXT("FOH network"),FVector(Rear,0,76));
            Supply=FSocketPoint::Free(TEXT("Stage right distribution"),FVector(Upstage,StageRight,0));
        }

        Obj Endpoint(const FSocketPoint& Point,Obj Lead,const FString& Label,const FString& Connector,bool Out)
        {
            auto Node=Pt(Point.P);
            Node->SetStringField(TEXT("name"),Point.Name);
            if(Point.Device.IsEmpty())
            {
                Node->SetBoolField(TEXT("provisional"),true);
                Lead->SetStringField(Out?TEXT("fromPort"):TEXT("toPort"),Label);
                return Node;
            }
            const FString Prefix=Label.IsEmpty()?Connector+(Out?TEXT(" out"):TEXT(" in")):Label;
            const int32 N=++SocketCounts.FindOrAdd(Point.Device+TEXT("|")+Prefix);
            const FString Name=N==1?Prefix:Prefix+FString::Printf(TEXT(" %d"),N);
            Node->SetStringField(TEXT("id"),Point.Device);
            SetOffset(Node,Point.Local);
            const FString PortId=Id();
            auto Port=MakeShared<FJsonObject>();
            Port->SetStringField(TEXT("id"),PortId);
            Port->SetStringField(TEXT("deviceId"),Point.Device);
            Port->SetStringField(TEXT("name"),Name);
            Port->SetStringField(TEXT("direction"),Out?TEXT("out"):TEXT("in"));
            Port->SetStringField(TEXT("type"),Connector);
            SetOffset(Port,Point.Local);
            if(!WallId.IsEmpty())Port->SetStringField(TEXT("ledWall"),WallId);
            Ports.Add(Wrap(Port));
            Lead->SetStringField(Out?TEXT("fromPort"):TEXT("toPort"),Name);
            Lead->SetStringField(Out?TEXT("fromPortId"):TEXT("toPortId"),PortId);
            return Node;
        }

        void Link(const FString& Profile,const FSocketPoint& A,const FSocketPoint& B,FPath Path,
            const FString& From={},const FString& To={},const FString& Channel={})
        {
            const auto* Wire=UTSAVCableSubsystem::Presets().FindByPredicate([&](const FTSAVWirePreset& P){return Profile==P.Id;});
            if(!Wire)return;
            if(bPanel && A.Device==B.Device)Path.Add(B.P);
            else {Path.X(B.P.X);Path.Y(B.P.Y);Path.Z(B.P.Z);}
            if(Path.Points.Num()<2)return;
            auto Run=MakeShared<FJsonObject>();
            auto Lead=MakeShared<FJsonObject>();
            Lead->SetStringField(TEXT("profile"),Profile);
            Lead->SetNumberField(TEXT("qty"),1);
            if(!Channel.IsEmpty())Lead->SetStringField(TEXT("channel"),Channel);
            FString Connector=Wire->Connector;
            if(Profile==TEXT("custom"))
            {
                Connector=TEXT("Hoist loom");
                Lead->SetStringField(TEXT("media"),Connector);
                Lead->SetStringField(TEXT("signal"),TEXT("Motor power and control"));
            }
            Run->SetStringField(TEXT("id"),Id());
            if(!Department.IsEmpty())Run->SetStringField(TEXT("department"),Department);
            if(!WallId.IsEmpty())Run->SetStringField(TEXT("ledWall"),WallId);
            if(bPanel)
            {
                Run->SetBoolField(TEXT("jumper"),true);
                Run->SetNumberField(TEXT("loop"),.08);
            }
            Run->SetStringField(TEXT("name"),Connector+TEXT(" | ")+A.Name+TEXT(" to ")+B.Name);
            Run->SetStringField(TEXT("color"),Wire->Color);
            Run->SetObjectField(TEXT("from"),Endpoint(A,Lead,From,Connector,true));
            Run->SetObjectField(TEXT("to"),Endpoint(B,Lead,To,Connector,false));
            Run->SetNumberField(TEXT("slack"),10);
            if(!bPanel)Run->SetNumberField(TEXT("loop"),.5);
            Run->SetNumberField(TEXT("height"),0);
            Run->SetBoolField(TEXT("direct"),true);
            Run->SetStringField(TEXT("notes"),TEXT("Pre-run. Confirm endpoint locations, connector types, limits and service loops."));
            Values Via;
            for(int32 I=1;I+1<Path.Points.Num();++I)Via.Add(Wrap(Pt(Path.Points[I])));
            A.BindDrop(Via,true);
            B.BindDrop(Via,false);
            Run->SetArrayField(TEXT("via"),Via);
            Run->SetArrayField(TEXT("cables"),Values{Wrap(Lead)});
            Runs.Add(Wrap(Run));
        }

        // FOH leaves behind the workstation, runs along the audience rear
        // wall, then up the stage-right wall. Never cross the seating area.
        FPath AlongStageRight(FPath Path,double EndX) const
        {
            Path.Z(0);Path.X(Rear);Path.Y(StageRight);Path.X(EndX);
            return Path;
        }
        FPath Trunk(FPath Path) const { return AlongStageRight(Path,Upstage); }
        FPath Trunk(const FSocketPoint& Source) const { return Trunk(FPath(Source)); }
        // Keep a shared rear-wall corridor. Compare the complete runs down
        // both side walls, including the cross at the upstage end.
        FPath ToStage(const FSocketPoint& Start,double TargetY) const
        {
            const auto Cost=[&](double Y){return FMath::Abs(Start.P.Y-Y)+FMath::Abs(TargetY-Y);};
            const double Side=Cost(StageLeft)<Cost(StageRight)?StageLeft:StageRight;
            FPath Path(Start);
            Path.Z(0); Path.X(Rear); Path.Y(Side); Path.X(Upstage); Path.Y(TargetY);
            return Path;
        }
        void HousePower(const FSocketPoint& End)
        {
            auto Path=Trunk(End);
            Algo::Reverse(Path.Points);
            Link(TEXT("ac"),Supply,End,Path,TEXT("FOH feed"));
        }
        static void Pick(FPath& Path,const FSocketPoint& End,double TipY,double Height)
        {
            // From the device, follow the truss to SR, go straight upstage
            // to the wall, then drop to the floor. Supply is at the SR corner.
            Path.Y(TipY);Path.Z(Height);Path.X(End.P.X);Path.Y(End.P.Y);Path.Z(End.P.Z);
        }
        void Motors(AActor* Rig,double TipY)
        {
            TGuardValue<FString> Guard(Department,TEXT("Rigging"));
            TArray<FVector> Centers;
            MotorPoints(Rig,Centers);
            for(int32 I=0;I<Centers.Num();++I)
            {
                const FString Suffix=FString::Printf(TEXT(" / Motor %d"),I+1);
                FSocketPoint Motor{Key(Rig)+Suffix,UTSAVCableSubsystem::NameOf(Rig)+Suffix,Centers[I]};
                FPath Path(Supply);
                Pick(Path,Motor,TipY,Centers[I].Z);
                Link(TEXT("custom"),Supply,Motor,Path,TEXT("Motor controller"),TEXT("Hoist"));
            }
        }
        void StageDrop(const FString& Profile,const FSocketPoint& End,bool Power=false,bool Reverse=false,bool Flown=false)
        {
            const auto& Source=Power?Supply:Desk;
            FPath Path=Power?FPath(Supply):ToStage(Desk,End.P.Y);
            Path.Y(End.P.Y);
            if(Flown)Path.Z(End.P.Z);
            Path.X(End.P.X);Path.Z(End.P.Z);
            if(Reverse)Algo::Reverse(Path.Points);
            Link(Profile,Reverse?End:Source,Reverse?Source:End,Path);
        }

        // A curved wall's nominal width is its unfolded length. Land the loom
        // on an actual cabinet by the SR corner, even with empty grid cells.
        static FSocketPoint ScreenPort(ATSAVLEDWall* Wall,bool Flown)
        {
            auto Screen=FSocketPoint::At(Wall);
            auto* Mesh=Wall->FindComponentByClass<UProceduralMeshComponent>();
            const auto* Frame=Mesh?Mesh->GetProcMeshSection(1):nullptr;
            if(!Frame||Frame->ProcVertexBuffer.IsEmpty())return Screen;
            const auto& Transform=Mesh->GetComponentTransform();
            const FBox Bounds=Mesh->CalcBounds(Transform).GetBox();
            const double Height=Flown?Bounds.Max.Z:Bounds.Min.Z;
            double Best=TNumericLimits<double>::Max();
            for(const auto& V:Frame->ProcVertexBuffer)
            {
                const FVector P=Transform.TransformPosition(V.Position);
                const double Score=FMath::Square(P.Y-Bounds.Min.Y)+FMath::Square(P.Z-Height);
                // Prefer the rear of the cabinet for equally close points.
                if(Score<Best || (FMath::IsNearlyEqual(Score,Best,.01)&&P.X>Screen.P.X))
                {
                    Best=Score;
                    Screen.P=P;
                }
            }
            Screen.Local=Heading(Wall).UnrotateVector(Screen.P-Origin(Wall));
            return Screen;
        }

        #include "TSAVPanelRouting.inl"

        void Video(ATSAVVideoSwitcher* Router,const TArray<ATSAVCameraActor*>& Cameras,const TArray<ATSAVLEDWall*>& Walls)
        {
            const auto Switch=FSocketPoint::At(Router);
            Department=TEXT("Video");
            HousePower(Switch);
            for(int32 I=0;I<Cameras.Num();++I)
            {
                const bool PTZ=Cameras[I]->IsPTZ();
                auto Cam=FSocketPoint::At(Cameras[I],PTZ?-20.:0.);
                FPath Drop(Cam);
                // Dual heads share a pole. Run along its crossbar before dropping
                // to the floor, but keep every endpoint bound to its own camera.
                if(PTZ)
                    for(const auto& Center:CameraCenters)
                        if(FMath::Abs(Center.X-Cam.P.X)<.1 && FMath::Abs(Center.Y-Cam.P.Y)<=FTSAVEventVideo::PlateSide*.5)
                        {
                            Drop.Y(Center.Y);
                            break;
                        }
                Cam.Drop=FSocketPoint::EDrop::Camera;
                Cam.CrossbarY=Drop.Points.Last().Y-Cam.P.Y;
                FPath Patch=Drop;
                Patch.ToDesk(Switch);
                Link(TEXT("sdi3"),Cam,Switch,Patch,TEXT("SDI out"),FString::Printf(TEXT("SDI in %d"),I+1));
                if(PTZ)
                {
                    FPath Control=Drop;
                    Control.ToDesk(Desk);
                    Algo::Reverse(Control.Points);
                    Link(TEXT("cat6"),Desk,Cam,Control,FString::Printf(TEXT("PTZ control %d"),I+1),TEXT("PTZ LAN"));
                }
                FPath AC=Drop; AC.ToDesk(Desk);
                Algo::Reverse(AC.Points);
                Link(TEXT("ac"),Desk,Cam,AC,FString::Printf(TEXT("Camera AC %d"),I+1),TEXT("Power in"));
            }
            for(auto* Wall:Walls)
            {
                if (auto Saved=WallPlans.FindRef(Key(Wall)))
                {
                    const auto* Model=TSAVNovaStar::FindProcessor(Text(Saved,TEXT("model")));
                    const auto Mode=Text(Saved,TEXT("mode"));
                    const auto* Fiber=Mode==TEXT("fiber") ? TSAVNovaStar::FindExtender(Text(Saved,TEXT("extender"))) : nullptr;
                    double Limit=0;
                    Saved->TryGetNumberField(TEXT("limit"),Limit);
                    if(!Model || (Mode==TEXT("fiber") && !Fiber) ||
                       !PanelRoutes(Wall,*Model,Fiber,Mode,int32(Number(Saved,TEXT("size"))),
                        int32(FMath::Clamp(Limit,0.,10000000.)),int32(Number(Saved,TEXT("loomSize"),8)),Router).IsEmpty())
                        bRejectedPlan=true;
                    continue;
                }
                const auto Size=Wall->GetEffectivePanelResolution();
                const auto& Standard=TSAVNovaStar::Processors[0];
                const auto* Large=TSAVNovaStar::FindProcessor(TEXT("CX40 Pro"));
                const auto& Default=Large && int64(Size.X)*Size.Y>Standard.PixelsPerPort?*Large:Standard;
                const FString Error=PanelRoutes(Wall,Default,nullptr,TEXT("stage"),Wall->PanelsPerCircuit,0,8,Router);
                if(!Error.IsEmpty())
                {
                    // Keep an oversized cabinet explicit. Never distribute part of a tile to a second port.
                    const auto Patch=ScreenPort(Wall,false);
                    Link(TEXT("soc"),Supply,Patch,FPath(Supply),TEXT("Video feed"),TEXT("Wall distribution"));
                    if(!Runs.IsEmpty())AsObj(Runs.Last())->SetStringField(TEXT("notes"),Error);
                }
            }
        }

        void Confidence(ATSAVVideoSwitcher* Router,ATSAVConfidenceMonitor* Monitor)
        {
            auto Display=FSocketPoint::At(Monitor);
            Display.P=Monitor->CableWorld();
            Display.Local=Heading(Monitor).UnrotateVector(Display.P-Origin(Monitor));
            Display.Drop=FSocketPoint::EDrop::Monitor;
            const auto Switch=FSocketPoint::At(Router);
            // Approach a downstage monitor from the nearer side. Keep the
            // last perpendicular turn attached when the monitor moves.
            const auto Cost=[&](double Y){return FMath::Abs(Switch.P.Y-Y)+FMath::Abs(Display.P.Y-Y);};
            FPath Signal(Switch);
            Signal.Z(0); Signal.X(Rear); Signal.Y(Cost(StageLeft)<Cost(StageRight)?StageLeft:StageRight);
            Signal.X(Display.P.X);
            Link(TEXT("sdi3b"),Switch,Display,Signal,
                Monitor->VideoBusName.ToString(),TEXT("Confidence SDI"));
            Link(TEXT("ac"),Supply,Display,FPath(Supply),TEXT("Video feed"),TEXT("Monitor power"));
        }

        void Projector(ATSAVVideoSwitcher* Router,ATSAVProjection* Display)
        {
            // Match the planner's separate, powered / lens device. It tracks
            // the projector when the operator edits throw or changes sides.
            const FSocketPoint Lens{Key(Display)+TEXT(" / lens"),UTSAVCableSubsystem::NameOf(Display)+TEXT(" / projector"),Display->LensWorld()};
            const auto Switch=FSocketPoint::At(Router);
            auto Route=[&](const FSocketPoint& Start)
            {
                FPath Path=Start.Device.IsEmpty()?FPath(Start):ToStage(Start,Lens.P.Y);
                Path.Y(Lens.P.Y);
                Path.X(Lens.P.X);
                Path.Z(Lens.P.Z);
                return Path;
            };
            Link(TEXT("sdi3b"),Switch,Lens,Route(Switch),Display->VideoBusName.ToString(),TEXT("Projector SDI"));
            Link(TEXT("cat6"),Desk,Lens,Route(Desk),TEXT("Video network"),TEXT("Projector LAN"));
            Link(TEXT("ac"),Supply,Lens,Route(Supply),TEXT("Video feed"),TEXT("Projector power"));
        }

        void Lighting(const TArray<ATSAVDMXFixture*>& Lights,const TArray<ATSAVF34Rig*>& Trusses,
            const FTSAVEventOptions& Options,const FTSAVEventLayout& L)
        {
            Department=TEXT("Lighting");
            int32 Index=0,Branch=0;
            for(auto* Rig:Trusses)
            {
                double TipY=Rig->GetActorLocation().Y;
                // Ring and corner assemblies may not start at stage right.
                for(int32 I=0;I<=72;++I)
                    TipY=FMath::Min(TipY,Rig->GetActorTransform().TransformPosition(Rig->Point(I/72.f)).Y);
                Motors(Rig,TipY);
                const bool Front=FMath::IsNearlyEqual(Rig->GetActorLocation().X,double(L.FrontTrussX),.01);
                const int32 Count=L.LightsOnTruss(Options,Front);
                const double Height=Rig->GetActorLocation().Z;
                int32 LastUniverse=-1;
                FSocketPoint Previous=Desk;
                FString Channel;
                for(int32 I=0;I<Count&&Lights.IsValidIndex(Index);++I,++Index)
                {
                    auto* Light=Lights[Index];
                    const auto End=FSocketPoint::At(Light);
                    const int32 Universe=Light->GetFixturePatch()->GetUniverseID();
                    const bool NewFeed=LastUniverse!=Universe;
                    const FString Socket=FString::Printf(TEXT("DMX U%d"),Universe);
                    FPath DMX=NewFeed?Trunk(Desk):FPath(Previous);
                    if(NewFeed)
                    {
                        Channel=FString::Printf(TEXT("U%d line %d"),Universe,++Branch);
                        Pick(DMX,End,TipY,Height);
                    }
                    else
                    {
                        DMX.Z(Height);DMX.X(End.P.X);DMX.Y(End.P.Y);
                    }
                    Link(TEXT("dmx"),NewFeed?Desk:Previous,End,DMX,NewFeed?Socket:TEXT("DMX thru"),TEXT("DMX in"),Channel);
                    FPath AC(Supply);
                    Pick(AC,End,TipY,Height);
                    Link(TEXT("true1"),Supply,End,AC,TEXT("Lighting feed"));
                    LastUniverse=Universe;
                    Previous=End;
                }
            }

            // Dragging a light changes its position, not its DMX address. Walk
            // the shorter arc between actual endpoints in either direction.
            if(L.Uplights.IsEmpty())return;
            constexpr double Inset=FTSAVUplightPoint::SetbackCm;
            const double W=L.RoomWidthCm-2*Inset,D=L.RoomDepthCm-2*Inset;
            const double X0=L.StageDepthCm*.5+L.UpstageCm-Inset,Y0=-W*.5;
            const FVector Corners[]={{X0,Y0,0},{X0,Y0+W,0},{X0-D,Y0+W,0},{X0-D,Y0,0}};
            auto Wall=[&](int32 I)
            {
                if(I<0)return 0; // Distribution at the upstage SR corner.
                const auto& Aim=L.Uplights[I].Outward;
                return Aim.X>0 ? 0 : Aim.Y>0 ? 1 : Aim.X<0 ? 2 : 3;
            };
            auto Station=[&](int32 I)
            {
                if(I<0)return 0.;
                const auto& P=L.Uplights[I].Position;
                switch(Wall(I))
                {
                case 0:return P.Y-Y0;
                case 1:return W+X0-P.X;
                case 2:return 2*W+D-(P.Y-Y0);
                default:return 2*(W+D)-(X0-P.X);
                }
            };
            auto Perimeter=[&](FPath& Path,int32 From,int32 To)
            {
                const FVector Finish=L.Uplights[To].Position;
                const int32 Last=Wall(To);
                int32 Edge=Wall(From);
                const double Delta=Station(To)-Station(From);
                // Inset endpoints can project to the same corner from opposite walls.
                const bool Clockwise=FMath::IsNearlyZero(Delta,.001) ? Last==(Edge+1)%4 :
                    FMath::Abs(Delta)>W+D ? Delta<0 : Delta>0;
                const FVector Start=Path.Points.Last();
                const bool Straight=Edge==Last && (FMath::IsNearlyEqual(Start.Y,Finish.Y,.01) ||
                    FMath::IsNearlyEqual(Start.X,Finish.X,.01));
                if(!Straight)
                {
                    // Rejoin the perimeter before leaving an inset fixture.
                    if(Edge%2)Path.Y(Corners[Edge].Y);else Path.X(Corners[Edge].X);
                    while(Edge!=Last)
                    {
                        const int32 Corner=Clockwise ? (Edge+1)%4 : Edge;
                        Path.Y(Corners[Corner].Y);Path.X(Corners[Corner].X);
                        Edge=(Edge+(Clockwise ? 1 : 3))%4;
                    }
                }
                if(Last%2){Path.X(Finish.X);Path.Y(Finish.Y);}
                else {Path.Y(Finish.Y);Path.X(Finish.X);}
            };
            int32 LastUniverse=-1,ChainCount=0;
            FSocketPoint Previous=Desk;
            FString Channel;
            for(int32 I=0;I<L.Uplights.Num()&&Lights.IsValidIndex(Index);++I,++Index)
            {
                auto* Light=Lights[Index];
                const FVector Floor=L.Uplights[I].Position;
                auto End=FSocketPoint::At(Light);
                End.Local=Heading(Light).UnrotateVector(Floor-End.P);
                End.P=Floor;
                const int32 Universe=Light->GetFixturePatch()->GetUniverseID();
                const bool NewFeed=LastUniverse!=Universe||ChainCount>=32;
                if(NewFeed)
                {
                    Channel=FString::Printf(TEXT("U%d line %d"),Universe,++Branch);
                    ChainCount=0;
                }
                FPath DMX=NewFeed?FPath(Desk):FPath(Previous);
                if(!NewFeed)Perimeter(DMX,I-1,I);
                else
                {
                    // Start on the wall carrying this universe. A rear wall
                    // fixture should not travel to the stage and back.
                    DMX.Z(0);
                    switch(Wall(I))
                    {
                    case 0: DMX=ToStage(Desk,Floor.Y);DMX.X(Floor.X);break;
                    case 2: DMX.X(Rear);DMX.Y(Floor.Y);DMX.X(Floor.X);break;
                    default: DMX.X(Rear);DMX.Y(Wall(I)==1?StageLeft:StageRight);DMX.X(Floor.X);DMX.Y(Floor.Y);break;
                    }
                }
                Link(TEXT("dmx"),NewFeed?Desk:Previous,End,DMX,
                    NewFeed?FString::Printf(TEXT("DMX U%d"),Universe):TEXT("DMX thru"),TEXT("DMX in"),Channel);
                FPath AC(Supply);
                Perimeter(AC,-1,I);
                Link(TEXT("true1"),Supply,End,AC,TEXT("Perimeter feed"));
                LastUniverse=Universe;
                Previous=End;
                ++ChainCount;
            }
        }

        void Build(const TArray<AActor*>& Actors,const FTSAVEventOptions& Options,const FTSAVEventLayout& L)
        {
            TArray<ATSAVDMXFixture*> Lights;
            TArray<ATSAVF34Rig*> Trusses;
            TArray<ATSAVCameraActor*> Cameras;
            TArray<ATSAVLEDWall*> Walls;
            TArray<ATSAVProjection*> Projectors;
            TArray<ATSAVConfidenceMonitor*> Monitors;
            ATSAVVideoSwitcher* Router=nullptr;
            if(Options.bAudio||Options.HasVideo()||Options.bLighting)
            {
                HousePower(Desk);
                const auto Node=FSocketPoint::Free(TEXT("Stage right network drop"),Supply.P);
                Link(TEXT("cat6"),Desk,Node,Trunk(Desk),TEXT("Show network"),TEXT("Stage network"));
            }
            Department=TEXT("Audio");
            for(auto* Actor:Actors)
            {
                if(auto* Rig=Cast<ATSAVF34Rig>(Actor))Trusses.Add(Rig);
                else if(auto* Drape=Cast<ATSAVDrape>(Actor))Motors(Drape,-Drape->GetSpec().Width*.5);
                else if(auto* Light=Cast<ATSAVDMXFixture>(Actor))Lights.Add(Light);
                else if(auto* Camera=Cast<ATSAVCameraActor>(Actor))Cameras.Add(Camera);
                else if(auto* Wall=Cast<ATSAVLEDWall>(Actor))
                {
                    Walls.Add(Wall);
                    if(auto* Backdrop=Cast<ATSAVBackdropWall>(Wall); Backdrop && Backdrop->bFlown)
                        Motors(Backdrop,Backdrop->StageRightTipY());
                }
                else if(auto* Display=Cast<ATSAVProjection>(Actor))Projectors.Add(Display);
                else if(auto* Monitor=Cast<ATSAVConfidenceMonitor>(Actor))Monitors.Add(Monitor);
                else if(auto* Switcher=Cast<ATSAVVideoSwitcher>(Actor))Router=Switcher;
                else if(auto* Piece=Cast<ATSAVEventScenery>(Actor);Piece&&Options.bAudio)
                {
                    const auto Kind=Piece->GetSettings().Kind;
                    if(Kind==ETSAVEventPiece::Lectern||Kind==ETSAVEventPiece::Band)
                        StageDrop(TEXT("xlr"),FSocketPoint::At(Piece,100),false,true);
                    else if(Kind==ETSAVEventPiece::SoundStack)
                    {
                        StageDrop(TEXT("xlr"),FSocketPoint::At(Piece,80));
                        StageDrop(TEXT("ac"),FSocketPoint::At(Piece,15),true);
                    }
                }
                else if(auto* Audio=Cast<ATSAVAudioActor>(Actor))
                {
                    const auto* Model=Audio->GetModel();
                    if(!Model)continue;
                    const auto End=FSocketPoint::At(Audio,Audio->IsFlown()?0:(Audio->IsSideways()?Model->WidthCm:Model->HeightCm)*.5);
                    if(Audio->IsFlown())
                    {
                        // Bring both hangs to a common SR pick before the wall drop.
                        const double TipY=-L.StageWidthCm*.5-L.PAOffsetCm-L.WingCm*.5;
                        Motors(Audio,FMath::Max(StageRight+1.,TipY));
                    }
                    const bool Rack=Model->Kind==ETSAVAudioKind::Amp||Model->Kind==ETSAVAudioKind::Processor;
                    if(Rack||Model->bPowered)
                    {
                        StageDrop(Rack?TEXT("cat6"):TEXT("xlr"),End,false,false,Audio->IsFlown());
                        if(!Model->bRemoteDC)StageDrop(TEXT("ac"),End,true,false,Audio->IsFlown());
                    }
                    else
                    {
                        auto Amp=FSocketPoint::Free(TEXT("Stage right amplifier"),Supply.P);
                        FPath Path(Amp);
                        Path.Y(End.P.Y);
                        if(Audio->IsFlown())Path.Z(End.P.Z);
                        Link(TEXT("nl4"),Amp,End,Path,TEXT("Speaker out"));
                    }
                }
            }
            if(Router)
            {
                // Secondary PTZ heads spawn beside their partner but have their
                // own input numbers after all primary feeds.
                Cameras.StableSort([](const ATSAVCameraActor& A,const ATSAVCameraActor& B)
                {
                    return UE::ComparisonUtility::CompareNaturalOrder(A.CameraLabel.ToString(),B.CameraLabel.ToString())<0;
                });
                Video(Router,Cameras,Walls);
                for(auto* Display:Projectors)Projector(Router,Display);
                for(auto* Monitor:Monitors)Confidence(Router,Monitor);
            }
            Lighting(Lights,Trusses,Options,L);
        }
    };
}

// Save as one planner mutation. Undo/redo exchanges only this build's runs
// and ports, retaining planner edits in other departments and older routes.
bool UTSAVCableSubsystem::PreRun(const TArray<AActor*>& Actors,const FTSAVEventOptions& Options,
    const FTSAVEventLayout& Layout,TFunction<void(bool)>& Toggle)
{
    using namespace TSAVWire;
    ATSAVEventScenery* Control=nullptr;
    for(auto* Actor:Actors)
        if(auto* Set=Cast<ATSAVEventScenery>(Actor);Set&&Set->GetSettings().Kind==ETSAVEventPiece::ControlDesk)
        {Control=Set;break;}
    if(!Control||!Sync())return false;
    FPreRuns New(Control,Layout);
    New.Build(Actors,Options,Layout);
    if(New.Runs.IsEmpty())return true;
    for (const auto& Run:New.Runs) AsObj(Run)->SetBoolField(TEXT("eventRun"),true);
    struct FState
    {
        TSet<FString> DeviceIds;
        Values Runs,Ports;
        FString Active;
    };
    auto State=MakeShared<FState>();
    for(auto* Actor:Actors)State->DeviceIds.Add(Key(Actor));
    State->Runs=MoveTemp(New.Runs);
    State->Ports=MoveTemp(New.Ports);
    State->Active=Text(AsObj(State->Runs[0]),TEXT("id"));
    auto Apply=[Weak=TWeakObjectPtr<UTSAVCableSubsystem>(this),Expected=Session,State](bool Add)
    {
        auto* Self=Weak.Get();
        if(!Self||!Self->Sync()||Self->Session!=Expected)return false;
        auto Runs=List(Self->Cable,TEXT("runs"));
        auto Ports=List(Self->Cable,TEXT("ports"));
        const FString Current=Text(Self->Cable,TEXT("activeId"));
        if(Add)
        {
            Runs.Append(State->Runs);
            Ports.Append(State->Ports);
            Self->Cable->SetStringField(TEXT("activeId"),State->Active);
            State->Runs.Reset();State->Ports.Reset();
        }
        else
        {
            auto Owned=[&](FString Device)
            {
                int32 Slash;
                if(Device.FindChar(TEXT(' '),Slash))Device.LeftInline(Slash);
                return State->DeviceIds.Contains(Device);
            };
            Runs.RemoveAll([&](const auto& V)
            {
                const auto Run=AsObj(V);
                if(!Owned(Text(Child(Run,TEXT("from")),TEXT("id")))&&!Owned(Text(Child(Run,TEXT("to")),TEXT("id"))))return false;
                State->Runs.Add(V);
                return true;
            });
            Ports.RemoveAll([&](const auto& V)
            {
                if(!Owned(Text(AsObj(V),TEXT("deviceId"))))return false;
                State->Ports.Add(V);
                return true;
            });
            State->Active=Current;
            Self->Cable->SetStringField(TEXT("activeId"),Runs.Num()?Text(AsObj(Runs[0]),TEXT("id")):FString());
        }
        Self->Cable->SetArrayField(TEXT("runs"),Runs);
        Self->Cable->SetArrayField(TEXT("ports"),Ports);
        return Self->Write();
    };
    if(!Apply(true))return false;
    Toggle=[Apply](bool Add){Apply(Add);};
    return true;
}

// Rebuild only the builder's automatic routes. The rest of the show plan, including manually
// drawn routes to generated devices, remains editable across both sides of the undo command.
bool UTSAVCableSubsystem::UpdatePreRun(const TArray<AActor*>& Actors,const TArray<AActor*>& Previous,
    const FTSAVEventOptions& Options,const FTSAVEventLayout& Layout,TFunction<void(bool)>& Toggle)
{
    using namespace TSAVWire;
    ATSAVEventScenery* Control=nullptr;
    for (auto* Actor:Actors)
        if (auto* Set=Cast<ATSAVEventScenery>(Actor);Set && Set->GetSettings().Kind==ETSAVEventPiece::ControlDesk)
        {Control=Set;break;}
    if (!Control || !Sync()) return false;
    TSet<FString> Devices;
    TMap<FString,ATSAVLEDWall*> Walls;
    for (auto* Actor:Previous)
    {
        Devices.Add(Key(Actor));
        if (auto* Wall=Cast<ATSAVLEDWall>(Actor)) Walls.Add(Key(Actor),Wall);
    }
    auto Owned=[&](FString Id)
    {
        Id.RemoveFromEnd(TEXT(" / lens"));
        return Devices.Contains(Id);
    };
    FPreRuns New(Control,Layout);
    struct FDelta
    {
        Values Runs,Ports;
        FString Active;
        TSet<FString> RunIds,PortIds;
    };
    auto Before=MakeShared<FDelta>(),After=MakeShared<FDelta>();
    Before->Active=Text(Cable,TEXT("activeId"));
    TSet<FString> InUse;
    for (const auto& Value:List(Cable,TEXT("runs")))
    {
        auto Run=AsObj(Value);
        const FString Wall=Text(Run,TEXT("ledWall"));
        const bool Generated=Yes(Run,TEXT("eventRun")) || Walls.Contains(Wall) ||
            (Text(Run,TEXT("notes")).StartsWith(TEXT("Pre-run.")) &&
             (Owned(Text(Child(Run,TEXT("from")),TEXT("id"))) || Owned(Text(Child(Run,TEXT("to")),TEXT("id")))));
        if (Generated)
        {
            Before->Runs.Add(Value);
            Before->RunIds.Add(Text(Run,TEXT("id")));
            if (auto PlanInfo=Child(Run,TEXT("wallPlan")); PlanInfo && Walls.Contains(Wall)) New.WallPlans.Add(Wall,PlanInfo);
        }
        for (const auto& Wire:List(Run,TEXT("cables")))
            for (auto Field:{TEXT("fromPortId"),TEXT("toPortId")})
                if (const auto Port=Text(AsObj(Wire),Field);!Port.IsEmpty()) (Generated ? Before->PortIds : InUse).Add(Port);
    }
    for (const auto& Id:InUse) Before->PortIds.Remove(Id);
    for (const auto& Value:List(Cable,TEXT("ports")))
    {
        auto Port=AsObj(Value);
        const FString Id=Text(Port,TEXT("id"));
        if (Before->PortIds.Contains(Id) || (Walls.Contains(Text(Port,TEXT("ledWall"))) && !InUse.Contains(Id)))
        {
            Before->PortIds.Add(Id);
            Before->Ports.Add(Value);
        }
    }
    if (Options.bPreRunCables)
    {
        for (auto* Actor:Actors)
            if (auto* Wall=Cast<ATSAVLEDWall>(Actor))
                if (auto* Old=Walls.FindRef(Key(Actor));Old && Old->PanelsPerCircuit!=Wall->PanelsPerCircuit)
                    if (auto Saved=New.WallPlans.FindRef(Key(Actor)))
                    {
                        auto Copy=MakeShared<FJsonObject>();
                        Copy->Values=Saved->Values;
                        Copy->SetNumberField(TEXT("size"),Wall->PanelsPerCircuit);
                        New.WallPlans.Add(Key(Actor),Copy);
                    }
        New.Build(Actors,Options,Layout);
        if (New.bRejectedPlan) return false;
        After->Runs=MoveTemp(New.Runs);
        After->Ports=MoveTemp(New.Ports);
        for (auto& Value:After->Runs)
        {
            AsObj(Value)->SetBoolField(TEXT("eventRun"),true);
            After->RunIds.Add(Text(AsObj(Value),TEXT("id")));
        }
        for (auto& Value:After->Ports) After->PortIds.Add(Text(AsObj(Value),TEXT("id")));
    }
    if (Before->Runs.IsEmpty() && After->Runs.IsEmpty()) return true;
    auto Apply=[Weak=TWeakObjectPtr<UTSAVCableSubsystem>(this),Expected=Session,Before,After](bool Forward)
    {
        auto* Self=Weak.Get();
        if (!Self || !Self->Sync() || Self->Session!=Expected) return false;
        auto& From=*(Forward?Before:After);
        auto& To=*(Forward?After:Before);
        auto Runs=List(Self->Cable,TEXT("runs")),Ports=List(Self->Cable,TEXT("ports"));
        From.Runs.Reset(); From.Ports.Reset();
        Runs.RemoveAll([&](const auto& V){ if(!From.RunIds.Contains(Text(AsObj(V),TEXT("id")))) return false; From.Runs.Add(V); return true; });
        Ports.RemoveAll([&](const auto& V){ if(!From.PortIds.Contains(Text(AsObj(V),TEXT("id")))) return false; From.Ports.Add(V); return true; });
        From.Active=Text(Self->Cable,TEXT("activeId"));
        Runs.Append(To.Runs); Ports.Append(To.Ports);
        Self->Cable->SetArrayField(TEXT("runs"),Runs);
        Self->Cable->SetArrayField(TEXT("ports"),Ports);
        const FString Active=From.RunIds.Contains(From.Active) || From.Active.IsEmpty()? To.Active:From.Active;
        Self->Cable->SetStringField(TEXT("activeId"),!Active.IsEmpty()?Active:Runs.IsEmpty()?FString():Text(AsObj(Runs[0]),TEXT("id")));
        return Self->Write();
    };
    if (!Apply(true)) return false;
    Toggle=[Apply](bool Forward){Apply(Forward);};
    return true;
}

void UTSAVCableSubsystem::Catalog(const TSharedPtr<FJsonObject>& Result)
{
    using namespace TSAVWire;
    using namespace TSAVNovaStar;
    auto Data=Ensure(Result,TEXT("nova"));
    Values Controllers,Converters;
    for(const auto& P:Processors)
    {
        auto O=MakeShared<FJsonObject>();
        O->SetStringField(TEXT("model"),P.Model);
        O->SetNumberField(TEXT("ports"),P.Ports);
        O->SetNumberField(TEXT("total"),double(P.TotalPixels));
        O->SetNumberField(TEXT("limit"),P.PixelsPerPort);
        O->SetStringField(TEXT("notes"),P.Notes);
        O->SetBoolField(TEXT("fiberOnly"),RequiresFiber(P));
        Values Options;
        for(const auto& E:Extenders)if(Compatible(P,E))Options.Add(MakeShared<FJsonValueString>(E.Model));
        O->SetArrayField(TEXT("compatible"),Options);
        Controllers.Add(Wrap(O));
    }
    for(const auto& E:Extenders)
    {
        auto O=MakeShared<FJsonObject>();
        O->SetStringField(TEXT("model"),E.Model);
        O->SetNumberField(TEXT("ports"),E.Ports);
        O->SetStringField(TEXT("notes"),E.Notes);
        Converters.Add(Wrap(O));
    }
    Data->SetArrayField(TEXT("processors"),Controllers);
    Data->SetArrayField(TEXT("extenders"),Converters);
}

// Produce a preview only. The planner commits it through the usual
// revision-checked save, so a rejected preview never deletes a patch.
void UTSAVCableSubsystem::PlanWall(const TSharedPtr<FJsonObject>& Request,const TSharedPtr<FJsonObject>& Scene,
    const TSharedPtr<FJsonObject>& Result)
{
    using namespace TSAVWire;
    using namespace TSAVNovaStar;
    const FString Mode=Text(Request,TEXT("mode"));
    const auto* P=FindProcessor(Text(Request,TEXT("model")));
    const auto* E=Mode==TEXT("fiber")?FindExtender(Text(Request,TEXT("extender"))):nullptr;
    auto Fail=[&](const FString& Message){Result->SetStringField(TEXT("error"),Message);};
    if(!P || !Sync())return Fail(TEXT("Check the selected processor and reopen the project."));
    auto* Wall=Cast<ATSAVLEDWall>(Find(Text(Request,TEXT("wall"))));
    if(!Wall)return Fail(TEXT("Select a wall in the current show."));
    ATSAVEventScenery* Control=nullptr;
    for(TActorIterator<ATSAVEventScenery> It(GetWorld());It;++It)
        if(It->GetSettings().Kind==ETSAVEventPiece::ControlDesk){Control=*It;break;}
    if(!Control && Mode!=TEXT("stage"))return Fail(TEXT("Place a control desk at FOH to run a trunk."));
    ATSAVVideoSwitcher* Router=nullptr;
    for(TActorIterator<ATSAVVideoSwitcher> It(GetWorld());It;++It){Router=*It;break;}
    auto Room=Child(Scene,TEXT("room"));
    FTSAVEventLayout Layout;
    Layout.RoomWidthCm=FMath::Max(100.,Number(Room,TEXT("width"),18)*100.);
    Layout.RoomDepthCm=FMath::Max(100.,Number(Room,TEXT("depth"),24)*100.);
    Layout.StageDepthCm=0;
    Layout.UpstageCm=Number(Room,TEXT("cx"))*100.+Layout.RoomDepthCm*.5;
    FPreRuns New(Control,Layout);
    const double OriginY=Number(Room,TEXT("cy"))*100.;
    New.StageRight+=OriginY; New.StageLeft+=OriginY; New.Supply.P.Y=New.StageRight;
    double PixelLimit=0;
    if(!Request->TryGetNumberField(TEXT("limit"),PixelLimit)||!FMath::IsFinite(PixelLimit))PixelLimit=0;
    const auto Error=New.PanelRoutes(Wall,*P,E,Mode,int32(Number(Request,TEXT("size"),Wall->PanelsPerCircuit)),
        int32(FMath::Clamp(PixelLimit,0.,10000000.)),int32(Number(Request,TEXT("loomSize"),8)),Router);
    if(!Error.IsEmpty())return Fail(Error);
    Result->SetArrayField(TEXT("runs"),New.Runs);
    Result->SetArrayField(TEXT("ports"),New.Ports);
}
