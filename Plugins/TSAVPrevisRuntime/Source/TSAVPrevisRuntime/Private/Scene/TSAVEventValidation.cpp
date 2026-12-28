// Copyright TSAV. All Rights Reserved.
// Packaged, development-only checks. Use an isolated -UserDir when running event validation.
#if !UE_BUILD_SHIPPING
#include "Scene/TSAVEventBuilder.h"
#include "TSAVCameraRiser.h"
#include "Scene/TSAVBackdropWall.h"
#include "Lighting/TSAVHouseLights.h"
#include "UI/TSAVLEDWallConfiguratorWidget.h"
#include "Audio/TSAVAudio.h"
#include "Cable/TSAVCableData.h"
#include "Components/SpotLightComponent.h"
#include "Components/SceneCaptureComponent2D.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Containers/Ticker.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "HAL/IConsoleManager.h"
#include "ImageUtils.h"
#include "Interaction/TSAVCommandSubsystem.h"
#include "Interaction/TSAVPlayerController.h"
#include "Interaction/TSAVSceneObjectComponent.h"
#include "JsonObjectConverter.h"
#include "Serialization/JsonSerializer.h"
#include "Library/DMXEntityFixturePatch.h"
#include "Lighting/TSAVLightTools.h"
#include "UI/TSAVLightPanel.h"
#include "Misc/App.h"
#include "Misc/CommandLine.h"
#include "Misc/DelayedAutoRegister.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"
#include "ProceduralMeshComponent.h"
#include "Project/TSAVProjectSubsystem.h"
#include "Project/TSAVPlanningSubsystem.h"
#include "Scene/TSAVSceneGenerator.h"
#include "TSAVDMXFixture.h"
#include "TSAVDMXFixtureCatalog.h"
#include "TSAVLEDWall.h"
#include "TSAVPrevisRuntime.h"
#include "TSAVVideoSwitcher.h"
#include "UI/TSAVSwitcherWidget.h"
#include "Video/TSAVCameraActor.h"
#include "Video/TSAVConfidenceMonitor.h"
#include "Timeline/TSAVTimeline.h"
#include "Engine/GameViewportClient.h"
#include "Interaction/TSAVViewerPreferences.h"
#include "Materials/MaterialInterface.h"
#include "UnrealClient.h"

namespace TSAVEventValidation
{
	static const TCHAR* Names[] = {TEXT("Conference"), TEXT("Concert"), TEXT("Worship"), TEXT("Banquet")};

	static UWorld* ReadyWorld()
	{
		if (GEngine) for (const auto& Context : GEngine->GetWorldContexts())
		{
			auto* World = Context.World();
			if (World && World->IsGameWorld() && World->HasBegunPlay() && World->GetGameInstance()
				&& Cast<ATSAVPlayerController>(World->GetFirstPlayerController())) return World;
		}
		return nullptr;
	}

	static bool Failure(const FString& Detail)
	{
		UE_LOG(LogTSAVPrevisRuntime, Error, TEXT("TSAV_EVENTS_FAIL %s"), *Detail);
		return false;
	}

	static int32 ObjectCount(UWorld* World)
	{
		int32 Count = 0;
		for (TActorIterator<AActor> It(World); It; ++It)
			if (It->FindComponentByClass<UTSAVSceneObjectComponent>()) ++Count;
		return Count;
	}

	static bool Inspect(UWorld* World, const FTSAVEventOptions& Options, const FTSAVEventLayout& Layout, TSet<FGuid>& Reference)
	{
		TSet<FGuid> Ids;
		TSet<int32> Channels;
		TSet<int32> UplightIndices;
		int32 Guests = 0, Speakers = 0, Tables = 0, Stages = 0, Fixtures = 0, Cameras = 0, Trusses = 0;
		int32 Cabinets = 0, Desks = 0, MainCount = 0, Venues=0, Sections=0, Drapes=0;
		int32 Risers=0,Tripods=0;
		TArray<ATSAVLEDWall*> Walls;
		ATSAVVideoSwitcher* Switcher = nullptr;
		for (TActorIterator<AActor> It(World); It; ++It)
		{
			const auto* Meta = It->FindComponentByClass<UTSAVSceneObjectComponent>();
			if (!Meta) continue;
			if (!Meta->ObjectId.IsValid() || Ids.Contains(Meta->ObjectId) || Meta->DisplayName.IsEmpty()
				|| It->GetActorTransform().ContainsNaN()) return Failure(TEXT("Missing or duplicate object identity, label or transform"));
			Ids.Add(Meta->ObjectId);
			if (const auto* Decor = Cast<ATSAVEventScenery>(*It))
			{
				const auto& Piece = Decor->GetSettings();
				if (Piece.Kind==ETSAVEventPiece::CameraRiser || Piece.Kind==ETSAVEventPiece::CameraStand)
				{
					const bool bRiser=Piece.Kind==ETSAVEventPiece::CameraRiser;
					const int32 Id=FCString::Atoi(*Meta->DisplayName.ToString().Mid(4))-1;
					const double Rise=Options.Video.CameraRisers.FindRef(Id);
					if (!Layout.CameraPositions.IsValidIndex(Id) ||
						!Decor->GetActorLocation().Equals(FVector(FVector2D(Layout.CameraPositions[Id]),bRiser ? 0. : Rise),.02))
						return Failure(TEXT("Camera support does not match the Start map"));
					if (bRiser)
					{
						if (FMath::Abs(Piece.Height-Rise)>.01 || Piece.Width!=FTSAVEventVideo::RiserSide || Piece.Depth!=Piece.Width)
							return Failure(TEXT("Camera riser dimensions changed"));
						++Risers;
					}
					else ++Tripods;
				}
				if (Piece.Kind==Layout.Seating)
				{
					++Sections;
					Guests+=Piece.Count;
					const int32 Capacity=FTSAVEventBuilder::SeatsPerTable(Piece.Kind);
					if (Capacity>0) Tables+=(Piece.Count+Capacity-1)/Capacity;
					if (Options.Guests>1500 && Piece.Version!=2) return Failure(TEXT("Missing simplified audience"));
					if (Options.Seating.bCustom && !Layout.Sections.ContainsByPredicate([&](const FTSAVAudienceSection& S)
					{
						return Piece.Count==S.Guests && Piece.Columns==S.Columns &&
							FMath::IsNearlyEqual(Piece.Width,S.Width,.01f) && FMath::IsNearlyEqual(Piece.Depth,S.Depth,.01f) &&
							Decor->GetActorLocation().Equals(S.Center,.02);
					})) return Failure(TEXT("Built seating block differs from the Start preview"));
				}
				if (Piece.Kind==(Options.bOutdoor ? ETSAVEventPiece::Outdoor : ETSAVEventPiece::Room))
				{
					++Venues;
					if (Piece.bWashWalls!=(!Options.bOutdoor && !Layout.Uplights.IsEmpty())) return Failure(TEXT("Room wash setting lost"));
				}
				if (Piece.Kind==ETSAVEventPiece::Backdrop) return Failure(TEXT("Stock backdrop in new event"));
				if (Piece.Kind==ETSAVEventPiece::ScreenStand) return Failure(TEXT("Old LED feet still present"));
				if (Piece.Kind == ETSAVEventPiece::SoundStack) ++Speakers;
				if (Piece.Kind == ETSAVEventPiece::ControlDesk)
				{
					++Desks;
					const auto& Platform=Decor->GetFOHSpec();
					if (Platform.TableCount!=Options.FOH.TableCount || Platform.LegacyTableWidth!=0.f ||
						!FMath::IsNearlyEqual(Piece.Width,243.84f*Platform.TableCount,.01f) ||
						FMath::Abs(Layout.DeskY)+Platform.FootprintWidth()*.5f+120.f>Layout.RoomWidthCm*.5f+.01f)
						return Failure(TEXT("FOH table count, span or side clearance"));
					TArray<double> Tops;
					TInlineComponentArray<UInstancedStaticMeshComponent*> Parts(Decor);
					for (auto* Mesh : Parts)
						for (int32 Index=0;Index<Mesh->GetInstanceCount();++Index)
						{
							FTransform Pose;
							if (!Mesh->GetInstanceTransform(Index,Pose) ||
								!(Pose.GetScale3D()*100.).Equals(FVector(90.,243.84,6.),.01)) continue;
							if (FMath::Abs(Pose.GetLocation().Z-73.-Platform.Top())>.01)
								return Failure(TEXT("FOH table is not on the floor or riser"));
							Tops.Add(Pose.GetLocation().Y);
						}
					if (Tops.Num()!=Platform.TableCount) return Failure(TEXT("Missing eight-foot FOH table"));
					Tops.Sort();
					for (int32 Index=0;Index<Tops.Num();++Index)
						if (FMath::Abs(Tops[Index]-(Index-.5*(Tops.Num()-1))*243.84)>.01)
							return Failure(TEXT("FOH tables are not centered and contiguous"));
					if (Platform.bEnabled!=Options.FOH.bEnabled || !FMath::IsNearlyEqual(Platform.Top(),Options.FOH.Top()) ||
						!FMath::IsNearlyEqual(Platform.Width,Options.FOH.Width) || !FMath::IsNearlyEqual(Platform.Depth,Options.FOH.Depth) ||
						Platform.bSkirt!=Options.FOH.bSkirt || Decor->GetFOHItems().IsEmpty()==Options.FOH.bEnabled)
						return Failure(TEXT("FOH stage dimensions or equipment lost"));
					if (Platform.StairPlacement!=Options.FOH.StairPlacement || Platform.StairSteps!=Options.FOH.StairSteps ||
						!FMath::IsNearlyEqual(Platform.StairWidth,Options.FOH.StairWidth) || Platform.bStairRails!=Options.FOH.bStairRails)
						return Failure(TEXT("FOH stair configuration lost"));
					const int32 ExpectedStairs=(!Platform.bEnabled || !Platform.StairPlacement) ? 0 : Platform.StairPlacement==3 ? 2 : 1;
					int32 StairUnits=0;
					for(const auto& Item : Decor->GetFOHItems()) if(Item.Key.StartsWith(TEXT("stage-stairs-"))) StairUnits+=Item.Qty;
					if (StairUnits!=ExpectedStairs) return Failure(TEXT("FOH stair inventory"));
					if (Platform.bEnabled && (Layout.DeskX+FTSAVFOHStage::FrontX-Platform.Depth-Platform.RearReach() <
						Layout.StageDepthCm*.5f+Layout.UpstageCm-Layout.RoomDepthCm ||
						-Layout.DeskY+Platform.Width*.5f+Platform.SideReach(true)>Layout.RoomWidthCm*.5f ||
						Layout.DeskY+Platform.Width*.5f+Platform.SideReach(false)>Layout.RoomWidthCm*.5f))
						return Failure(TEXT("FOH stage outside room"));
					if (ExpectedStairs)
					{
						const FBox Bounds=Decor->CalculateComponentsBoundingBoxInLocalSpace(true);
						if (!Bounds.IsValid || Bounds.Min.Y>-Platform.Width*.5f-Platform.SideReach(true)+1. ||
							Bounds.Max.Y<Platform.Width*.5f+Platform.SideReach(false)-1. ||
							Bounds.Min.X>FTSAVFOHStage::FrontX-Platform.Depth-Platform.RearReach()+1.)
							return Failure(TEXT("FOH stair geometry missing"));
					}
					if (!It->GetActorLocation().Equals(FVector(Layout.DeskX,Layout.DeskY,0),.1) ||
						!Meta->DisplayName.ToString().StartsWith(TEXT("FOH"))) return Failure(TEXT("FOH desk location or label missing"));
				}
			}
			if (const auto* Drape=Cast<ATSAVDrape>(*It))
			{
				++Drapes;
				const auto& Spec=Drape->GetSpec();
				if (Spec.bFlown!=Options.Drape.bFlown || Spec.Color!=Options.Drape.Color ||
					Spec.HeaderRig.bBlack!=Options.Drape.HeaderRig.bBlack ||
					!FMath::IsNearlyEqual(Spec.Height,Options.Drape.Height) || !FMath::IsNearlyEqual(Spec.Width,Layout.DrapeWidth) ||
					!FMath::IsNearlyEqual(Spec.Bottom(),Options.Drape.Bottom()) ||
					!Drape->GetActorLocation().Equals(FVector(Layout.DrapeX,0,0),.1) ||
					Layout.DrapeX<Layout.StageDepthCm*.5f+FTSAVStagePlan::RearReach(Options.Stage)+30.f)
					return Failure(TEXT("Drape dimensions, placement or support mode lost"));
				TArray<FVector> DrapeMotors;
				Drape->GetMotorPositions(DrapeMotors);
				if (DrapeMotors.Num()!=(Spec.bFlown?Spec.HeaderRig.Picks:0) || Layout.WallHeightCm<Spec.OverallTop())
					return Failure(TEXT("Drape header motor count or vertical room clearance"));
			}
			if (const auto* PA=Cast<ATSAVAudioActor>(*It))
			{
				if (!PA->GetModel()) return Failure(TEXT("Missing audio catalog reference"));
				Cabinets+=PA->GetCount();
				if (Meta->DisplayName.ToString().StartsWith(TEXT("Front fill")))
				{
					const FVector At=PA->GetActorLocation(), Size=FTSAVAudioCatalog::SizeCm(*PA->GetModel(),1,0,false,0,{},Options.Audio.bRotateFills);
					if (PA->IsSideways()!=Options.Audio.bRotateFills || FMath::Abs(At.Z-Layout.StageHeightCm)>.05 ||
						FMath::Abs(At.X)+Size.X*.5>Layout.StageDepthCm*.5 ||
						FMath::Abs(At.Y)+Size.Y*.5>Layout.StageWidthCm*.5 ||
						At.X+Size.X*.5>=Layout.MonitorInsetCm-Layout.StageDepthCm*.5)
						return Failure(TEXT("Front fill off the deck or in a monitor row"));
				}
				if (PA->GetModel()->Id==Options.Audio.Main)
				{
					++MainCount;
					if (!Options.Audio.JointAnglesDeg.IsEmpty() && PA->GetJointAnglesDeg()!=Options.Audio.JointAnglesDeg)
						return Failure(TEXT("Per-joint hang angles lost"));
					const float DesiredYaw=PA->GetActorLocation().Y<0 ? -Options.Audio.ToeInDeg : Options.Audio.ToeInDeg;
					if (FMath::Abs(PA->GetActorRotation().Yaw-DesiredYaw)>.01 || PA->GetPickPoint()!=Options.Audio.ActivePick() ||
						PA->GetMotorCount()!=(Options.Audio.bFlown ? (Options.Audio.bTwoMotors ? 2 : 1) : 0) ||
						FMath::Abs(PA->GetTiltDeg()-Options.Audio.EffectiveTiltDeg())>.01)
						return Failure(TEXT("Incorrect PA yaw, tilt or fly hardware"));
					if (PA->GetCount()!=Options.Audio.MainPerSide || PA->IsFlown()!=Options.Audio.bFlown ||
						!FMath::IsNearlyEqual(PA->GetSplayDeg(),static_cast<float>(Options.Audio.SplayDeg))) return Failure(TEXT("Incorrect main PA configuration"));
				}
			}
			if (const auto* Deck=Cast<ATSAVStage>(*It))
			{
				++Stages;
				const auto& Spec=Deck->GetSpec();
				if (Spec.Steps!=Options.Stage.Steps || Spec.StairCount!=Options.Stage.StairCount ||
					!FMath::IsNearlyEqual(Spec.Width,Layout.StageWidthCm) || !FMath::IsNearlyEqual(Spec.Depth,Layout.StageDepthCm))
					return Failure(TEXT("Stage dimensions or stairs lost"));
			}
			if (Cast<ATSAVF34Rig>(*It)) ++Trusses;
			if (const auto* Scenic = Cast<ATSAVSceneGenerator>(*It))
			{
				const auto& Shape = Scenic->Settings;
				if (Shape.Kind == ETSAVScenicKind::Crowd) Guests += Shape.Columns * Shape.Rows;
				if (Shape.Kind == ETSAVScenicKind::Stage) ++Stages;
				if (Shape.Kind == ETSAVScenicKind::Truss) ++Trusses;
				if (!Scenic->GetPartCount()) return Failure(TEXT("Empty scenery"));
			}
			if (const auto* Light = Cast<ATSAVDMXFixture>(*It))
			{
				++Fixtures;
				const auto* Patch = Light->GetFixturePatch();
				if (!Patch || !Patch->GetActiveMode() || Patch->GetUniverseID() < 1 || Patch->GetStartingChannel() < 1
					|| Patch->GetChannelSpan() < 1 || Patch->GetStartingChannel() + Patch->GetChannelSpan() > 513)
					return Failure(TEXT("Invalid fixture patch"));
				if (Options.bAdvanced && (Patch->GetUniverseID()<Options.Rig.StartUniverse ||
					(Patch->GetUniverseID()==Options.Rig.StartUniverse && Patch->GetStartingChannel()<Options.Rig.StartAddress)))
					return Failure(TEXT("Rig starts before selected patch"));
				for (int32 I = 0; I < Patch->GetChannelSpan(); ++I)
				{
					const int32 Channel = Patch->GetUniverseID() * 512 + Patch->GetStartingChannel() + I;
					if (Channels.Contains(Channel)) return Failure(TEXT("Patch collision"));
					Channels.Add(Channel);
				}
				const auto* Beam = Light->GetBeamLightComponent();
				const FString Name=Meta->DisplayName.ToString();
				const bool bFloor=Name.StartsWith(TEXT("Uplight "));
				if (Options.bAdvanced)
				{
					const int32 Choice=bFloor ? Options.Rig.UplightModel : Name.StartsWith(TEXT("Front ")) ? Options.Rig.FrontModel : Options.Rig.RearModel;
					const auto& Models=FTSAVEventBuilder::LightOptions(bFloor);
					if (!Models.IsValidIndex(Choice) || Models[Choice]->Id!=Light->FixtureDefinitionId ||
						Models[Choice]->Channels!=Patch->GetChannelSpan() || Light->ProjectsBeam()==Models[Choice]->bPixels)
						return Failure(FString::Printf(TEXT("Incorrect startup fixture or patch %s"),*Name));
				}
				if (bFloor)
				{
					const int32 Index=FCString::Atoi(*Name.Mid(8,3))-1;
					if (!Layout.Uplights.IsValidIndex(Index) || UplightIndices.Contains(Index)) return Failure(TEXT("Missing or duplicate uplight identity"));
					UplightIndices.Add(Index);
					const auto& Point=Layout.Uplights[Index];
					if (!FMath::IsNearlyEqual(Light->GetPreviewChannel(TEXT("Pan")),.5f,.0001f) ||
						!FMath::IsNearlyEqual(Light->GetPreviewChannel(TEXT("Tilt")),.45f,.0001f))
						return Failure(TEXT("Uplight console home must be 50 pan / 45 tilt"));
					if (!Light->GetActorUpVector().Equals(FVector::UpVector,.0001) ||
						!Light->GetActorForwardVector().Equals(Point.Outward,.0001))
						return Failure(TEXT("Uplight base tilted or facing away from its wall"));
					if (!Beam || Beam->Intensity<=0 || Beam->GetForwardVector().Z<=0 ||
						FVector::DotProduct(Beam->GetForwardVector(),Point.Outward)<=0)
						return Failure(TEXT("Perimeter beam not aimed up toward the wall"));
					const FVector Origin=Beam->GetComponentLocation(), Ray=Beam->GetForwardVector();
					const double Angle=FMath::DegreesToRadians(9.);
					const FVector Expected=Point.Outward*FMath::Sin(Angle)+FVector::UpVector*FMath::Cos(Angle);
					if (!Light->IsPerimeterMount() || Light->PanOffsetDegrees!=0.f || Light->TiltOffsetDegrees!=0.f ||
						!Ray.Equals(Expected,.0001))
						return Failure(FString::Printf(TEXT("Uplight %s needs the shared 9 degree wall wash, got %s"),*Name,*Ray.ToString()));
					if (!Light->PreviewColor.Equals(Point.Color,.003f)) return Failure(TEXT("Uplight color not restored"));
					FBox Bounds(ForceInit), Base(ForceInit);
					TInlineComponentArray<UPrimitiveComponent*> Components(Light);
					for (const auto* Part : Components)
					{
						const auto* Mesh=Cast<UStaticMeshComponent>(Part);
						if (((Mesh && Mesh->GetStaticMesh()) || Part->ComponentHasTag(TEXT("ShowFixture"))) && Part->IsVisible() && !Part->bHiddenInGame)
						{
							const auto Box=Part->CalcBounds(Part->GetComponentTransform()).GetBox();
							Bounds+=Box;
							if (Light->HasFixedFloorAim() && Mesh && Mesh->GetStaticMesh()==Light->LensMesh &&
								(!Box.GetCenter().Equals(Origin,.02) || FMath::Abs(FVector::DotProduct(Mesh->GetUpVector(),Ray))<.99999))
								return Failure(TEXT("Uplight lens is out of alignment with its beam"));
							const auto* Parent=Part->GetAttachParent();
							if (Parent && Parent->GetAttachParent()==Light->GetRootComponent())
							{
								if (FMath::Abs(Parent->GetUpVector().Z)<.99999) return Failure(TEXT("Perimeter housing tilted"));
								Base+=Box;
							}
						}
					}
					if (!Bounds.IsValid || FMath::Abs(Bounds.Min.Z-Options.FloorSurfaceCm())>.02 ||
						FVector::Dist2D(Point.Position,(Base.IsValid ? Base : Bounds).GetCenter())>.02)
						return Failure(FString::Printf(TEXT("Uplight position mismatch %s"),*Name));
					continue;
				}
				if (!Light->ProjectsBeam())
				{
					if (Beam && Beam->IsVisible()) return Failure(TEXT("Pixel surface projected a beam"));
					continue;
				}
				if (!Beam || Beam->Intensity <= 0 || Beam->GetForwardVector().Z >= 0 ||
					(!Light->HeadMesh && !Light->FixtureDefinitionId.ToString().StartsWith(TEXT("SX_")) && !Light->BaseMesh))
					return Failure(TEXT("Missing light, beam, focus or head"));
				const auto Origin = Beam->GetComponentLocation(), Dir = Beam->GetForwardVector();
				const auto Hit = Origin + Dir * ((Layout.StageHeightCm - Origin.Z) / Dir.Z);
				if (FMath::Abs(Hit.X) > Layout.StageDepthCm * .5 || FMath::Abs(Hit.Y) > Layout.StageWidthCm * .5)
					return Failure(FString::Printf(TEXT("Beam missed the deck %s"), *Hit.ToString()));
			}
			if (const auto* Camera=Cast<ATSAVCameraActor>(*It))
			{
				const int32 Id=FCString::Atoi(*Meta->DisplayName.ToString().Mid(4))-1;
				if (!Layout.CameraPositions.IsValidIndex(Id) || !Camera->GetActorLocation().Equals(Layout.CameraPositions[Id],.02))
					return Failure(TEXT("Camera did not follow the tripod on the Start map"));
				if (const auto* Pin=Options.Video.CameraMoves.Find(Id); Pin && !FVector2D(Camera->GetActorLocation()).Equals(*Pin,.02))
					return Failure(TEXT("Camera no longer matches the original Start pin"));
				++Cameras;
			}
			if (auto* Wall = Cast<ATSAVLEDWall>(*It)) Walls.Add(Wall);
			if (auto* Router = Cast<ATSAVVideoSwitcher>(*It)) Switcher = Router;
		}
		if (Options.bAdvanced && Layout.Lights>0 && (!Channels.Contains(Layout.FirstUniverse*512+Layout.FirstAddress) ||
			!Channels.Contains(Layout.LastUniverse*512+Layout.LastAddress))) return Failure(TEXT("DMX range differs from startup preview"));
		if (UplightIndices.Num()!=Layout.Uplights.Num()) return Failure(TEXT("Wrong perimeter fixture count"));
		if (Drapes!=(Options.bDrape?1:0)) return Failure(TEXT("Incorrect drape count"));
		if (Reference.IsEmpty()) Reference = Ids;
		if (Reference.Num() != Ids.Num() || Reference.Difference(Ids).Num()) return Failure(TEXT("Unstable authoring IDs"));
		if (Desks!=1 || Cabinets!=Layout.AudioCount || MainCount!=(Options.bAdvanced && Options.bAudio ? 2 : 0))
			return Failure(FString::Printf(TEXT("FOH desks %d, PA/rack items %d expected %d, main arrays %d"),Desks,Cabinets,Layout.AudioCount,MainCount));
		const int32 TrussCount=Options.bAdvanced ? int32(Options.Rig.Front>0)+int32(Options.Rig.Rear>0) : 2;
		if (Sections!=Layout.Sections.Num() || Venues!=1) return Failure(TEXT("Incorrect seating section or venue type"));
		if (Stages != 1 || Guests != Options.Guests || Tables != Layout.Tables || Speakers != (Options.bAudio && !Options.bAdvanced ? 2 : 0)
			|| Fixtures != Layout.Lights || Trusses != (Options.bLighting ? TrussCount : 0))
			return Failure(FString::Printf(TEXT("Objects: stages %d guests %d tables %d speakers %d fixtures %d trusses %d"),
				Stages, Guests, Tables, Speakers, Fixtures, Trusses));
		if (!Options.bVideo)
		{
			const auto Bay=UTSAVSwitcherWidget::DeskPlacement(World,FTransform::Identity);
			if (!Bay.GetLocation().Equals(FVector(Layout.DeskX-12,Layout.DeskY,82+Options.FOH.Top()),.1))
				return Failure(TEXT("Manually adding video would miss the FOH worktop"));
			return (!Switcher && !Cameras && Walls.IsEmpty()) || Failure(TEXT("Unexpected video gear"));
		}
		if (!Switcher || Cameras != Layout.CameraCount || Walls.Num()!=Layout.ScreenCount || Tripods!=Cameras ||
			Risers!=Options.Video.CameraRisers.Num()) return Failure(TEXT("Incomplete camera setup"));
		if (!Switcher->GetActorLocation().Equals(FVector(Layout.DeskX-12,Layout.DeskY,82+Options.FOH.Top()),.1))
			return Failure(TEXT("Switcher not on workstation"));
		auto* Program = Switcher->GetOutputTexture(TEXT("Program"));
		auto* Preview = Switcher->GetOutputTexture(TEXT("Preview"));
		if (!Program || !Preview || (Cameras>1 && Program == Preview)) return Failure(TEXT("Expected live camera feeds"));
		if (UTSAVSwitcherWidget::FindRouter(World)!=Switcher || UTSAVSwitcherWidget::FindRouter(World,Walls[0])!=Switcher)
			return Failure(TEXT("Quick tools did not resolve the active FOH switcher"));
		// An input assigned to Preview must not touch the live wall. Direct
		// Program selection must reach all surfaces even without a subsequent cut.
		const auto ProgramId=Switcher->GetBusInputId(TEXT("Program"));
		const auto PreviewId=Switcher->GetBusInputId(TEXT("Preview"));
		if (!Switcher->SetBusInput(TEXT("Preview"),ProgramId) || !Switcher->SetBusInput(TEXT("Preview"),PreviewId))
			return Failure(TEXT("Video input selection failed"));
		for (const auto* Wall : Walls)
			if (Wall->GetDisplayedVideoTexture()!=Program) return Failure(TEXT("Preview changed a live screen"));
		if (!Switcher->SetBusInput(TEXT("Program"),PreviewId)) return Failure(TEXT("Could not take camera live"));
		for (const auto* Wall : Walls)
			if (Wall->GetDisplayedVideoTexture()!=Preview) return Failure(TEXT("Direct PGM selection was not published"));
		if (!Switcher->SetBusInput(TEXT("Program"),ProgramId)) return Failure(TEXT("Unable to restore Program"));
		for (int32 Step = 0; Step < 2; ++Step)
		{
			for (const auto* Wall : Walls)
			{
				const auto& Spec=Options.Video;
				if (Wall->bBlackFlownTruss!=Spec.bBlackFlownTruss)
					return Failure(TEXT("LED header finish changed"));
				if (Options.bAdvanced && (Wall->Columns!=Spec.Columns || Wall->Rows!=Spec.Rows ||
					!FMath::IsNearlyEqual(Wall->PanelWidthCm,Spec.WidthMm*.1f) || !FMath::IsNearlyEqual(Wall->PanelHeightCm,Spec.HeightMm*.1f) ||
					Wall->PanelResolutionX!=Spec.PixelsX || Wall->PanelResolutionY!=Spec.PixelsY || Wall->bShowPanelSeams!=Spec.bShowSeams ||
					Wall->CanvasResolution!=FIntPoint(Spec.PixelsX*Spec.Columns,Spec.PixelsY*Spec.Rows) ||
					Wall->bUseFantekTowers!=Spec.bUseFantekTowers || Wall->bFlown!=Spec.bFlown || Wall->bPanelPowerConfirmed!=Spec.bPanelPowerConfirmed ||
					Wall->PanelsPerCircuit!=Spec.PanelsPerCircuit || !FMath::IsNearlyEqual(Wall->PanelWatts,Spec.PanelWatts) ||
					!FMath::IsNearlyEqual(Wall->PanelPowerFactor,Spec.PanelPowerFactor) || !FMath::IsNearlyEqual(Wall->CircuitVolts,Spec.CircuitVolts)))
					return Failure(TEXT("Custom LED panel size, resolution or mapping changed"));
				if (!Wall->IsCanvasMappingValid() || Wall->GetVideoSwitcher() != Switcher || Wall->PanelLinks.Num() != (Options.bAdvanced ? Spec.Columns*Spec.Rows : 144)
					|| Wall->GetDisplayedVideoTexture() != (Step ? Preview : Program))
					return Failure(TEXT("LED wall lost its camera route or panel layout"));
			}
			Switcher->Cut();
		}
		return true;
	}

	static bool ValidateSeatingBlocks()
	{
		FTSAVEventOptions O;
		O.Seating={true,3,3,152.4f};
		O.Guests=121;
		FTSAVEventLayout L;
		FString Reason;
		for (int32 I=0; I<UE_ARRAY_COUNT(Names); ++I)
		for (int32 Format=0; Format<FTSAVEventBuilder::FormatCount; ++Format)
		{
			O.Preset=static_cast<ETSAVEventPreset>(I);
			O.Format=Format;
			O.bAdvanced=Format!=0;
			if (!FTSAVEventBuilder::Plan(O,L,Reason)) return Failure(Reason);
			const int32 Capacity=FMath::Max(1,FTSAVEventBuilder::SeatsPerTable(L.Seating));
			int32 Guests=0;
			const float Gap=O.Seating.AisleWidthCm;
			for (const auto& S : L.Sections)
			{
				const int32 PerRow=Capacity*S.Columns;
				const int32 Rows=(S.Guests+PerRow-1)/PerRow;
				const int32 First=S.FirstRow-1;
				if (S.Columns>O.Seating.MaxAcross || First%O.Seating.RowsPerBlock+Rows>O.Seating.RowsPerBlock)
					return Failure(TEXT("Block crosses a configured row or column limit"));
				const double Front=-L.StageDepthCm*.5-L.ApronCm-First*(S.Depth/Rows)-(First/O.Seating.RowsPerBlock)*Gap;
				const double Inner=FMath::Abs(S.Center.Y)-S.Width*.5;
				if (!FMath::IsNearlyEqual(S.Center.X+S.Depth*.5,Front,.01) ||
					Inner<Gap*.5-.01 || Inner+S.Width+Gap>L.RoomWidthCm*.5+.01)
					return Failure(TEXT("Incorrect cross, center or side aisle"));
				if (Inner>Gap*.5+.01 && !L.Sections.ContainsByPredicate([&](const FTSAVAudienceSection& Other)
				{
					return S.FirstRow==Other.FirstRow && S.Center.Y*Other.Center.Y>0 &&
						FMath::IsNearlyEqual(Inner-FMath::Abs(Other.Center.Y)-Other.Width*.5,double(Gap),.01);
				})) return Failure(TEXT("Incorrect width between adjacent blocks"));
				Guests+=S.Guests;
			}
			if (Guests!=O.Guests) return Failure(TEXT("Partial seating row lost guests"));
		}
		O.Seating.MaxAcross=0;
		if (FTSAVEventBuilder::Plan(O,L,Reason)) return Failure(TEXT("Accepted a zero-width block"));
		O.Seating={true,5,0,120.f};
		if (FTSAVEventBuilder::Plan(O,L,Reason)) return Failure(TEXT("Accepted a zero row limit"));
		O.Seating={true,5,6,0.f};
		if (FTSAVEventBuilder::Plan(O,L,Reason)) return Failure(TEXT("Accepted a zero aisle width"));
		UE_LOG(LogTSAVPrevisRuntime,Display,TEXT("TSAV_SEATING_BLOCKS_PASS formats=12"));
		return true;
	}

	static bool ValidateLayouts()
	{
		if (!ValidateSeatingBlocks()) return false;
		int32 Checked=0;
		for (int32 I=0; I<UE_ARRAY_COUNT(Names); ++I)
		for (int32 Format=0; Format<FTSAVEventBuilder::FormatCount; ++Format)
		for (bool bAdvanced : {false,true})
		for (int32 Expected : {1,17,1001,19999,20000})
		{
			FTSAVEventOptions O;
			O.Preset=static_cast<ETSAVEventPreset>(I);
			O.Format=Format;
			O.Guests=Expected;
			O.bAdvanced=bAdvanced;
			O.bOutdoor=bAdvanced;
			FTSAVEventLayout L;
			FString Reason;
			if (!FTSAVEventBuilder::Plan(O,L,Reason)) return Failure(Reason);
			int32 Sum=0, Tables=0;
			const int32 Capacity=FTSAVEventBuilder::SeatsPerTable(L.Seating);
			for (int32 A=0; A<L.Sections.Num(); ++A)
			{
				const auto& S=L.Sections[A];
				if (S.Guests<=0 || S.Columns<=0 || S.Guests>1500 ||
					FMath::Abs(S.Center.Y)+S.Width*.5 > L.RoomWidthCm*.5 ||
					S.Center.X+S.Depth*.5 > -L.StageDepthCm*.5-10 || S.Center.X-S.Depth*.5 < L.DeskX+100)
					return Failure(TEXT("Audience outside its venue or within FOH"));
				for (int32 B=0; B<A; ++B)
				{
					const auto& Other=L.Sections[B];
					if (FMath::Abs(S.Center.X-Other.Center.X)<(S.Depth+Other.Depth)*.5-.1 &&
						FMath::Abs(S.Center.Y-Other.Center.Y)<(S.Width+Other.Width)*.5-.1)
						return Failure(TEXT("Overlapping audience sections"));
				}
				if (Capacity) Tables+=(S.Guests+Capacity-1)/Capacity;
				Sum+=S.Guests;
			}
			if (Sum!=Expected || Tables!=L.Tables || L.Sections.Num()>300)
				return Failure(TEXT("Incorrect guest, table or section count"));
			++Checked;
		}
		UE_LOG(LogTSAVPrevisRuntime,Display,TEXT("TSAV_LAYOUTS_PASS tests=%d formats=12 maxGuests=20000"),Checked);
		return true;
	}

	static bool ValidateLightChoices()
	{
		const auto* Catalog=Cast<UTSAVDMXFixtureCatalog>(UTSAVDMXFixtureCatalog::DefaultCatalogPath.TryLoad());
		if (!Catalog) return Failure(TEXT("Missing DMX catalog"));
		const auto& Truss=FTSAVEventBuilder::LightOptions(false);
		const auto& Floor=FTSAVEventBuilder::LightOptions(true);
		TSet<FName> Expected;
		for (const auto& Def : Catalog->Fixtures)
			if (Def.IsLightOption()) Expected.Add(Def.DefinitionId);
		if (Truss.Num()!=Expected.Num() || Floor.Num()!=Expected.Num() || Expected.Num()<1706)
			return Failure(TEXT("The startup list does not represent every installed light"));
		TSet<FName> FloorIds;
		FTSAVEventOptions Options;
		Options.bAdvanced=Options.Rig.bPerimeter=true;
		Options.bVideo=Options.bAudio=false;
		Options.Rig.Front=Options.Rig.Rear=Options.Rig.UplightCount=1;
		Options.Rig.StartAddress=512;
		FTSAVEventLayout Layout;
		FString Message;
		int32 Large=INDEX_NONE;
		for (int32 I=0; I<Truss.Num(); ++I)
		{
			if (!Expected.Remove(Truss[I]->Id) || FloorIds.Contains(Floor[I]->Id) || !Truss.Contains(Floor[I]))
				return Failure(TEXT("Duplicate or invalid light in startup"));
			FloorIds.Add(Floor[I]->Id);
			Options.Rig.FrontModel=Options.Rig.RearModel=Options.Rig.UplightModel=I;
			if (!FTSAVEventBuilder::Plan(Options,Layout,Message) || Layout.Lights!=3 ||
				Layout.FirstUniverse!=(Truss[I]->Channels==1 ? 1 : 2) || Layout.LastAddress>512)
				return Failure(TEXT("Fixture layout unavailable for ")+Truss[I]->Name+TEXT(" ")+Message);
			if (Truss[I]->Channels>256) Large=I;
		}
		Options.Rig.FrontModel=Large;
		Options.Rig.Front=24;
		Options.Rig.StartUniverse=63990;
		if (Large==INDEX_NONE || FTSAVEventBuilder::Plan(Options,Layout,Message))
			return Failure(TEXT("Accepted a patch larger than the available universes"));
		UE_LOG(LogTSAVPrevisRuntime,Display,TEXT("TSAV_STARTUP_CATALOG_PASS truss=%d floor=%d rollover=1 overflow=1"),Truss.Num(),Floor.Num());
		return true;
	}

	static bool CheckScreenFeeds(const FString& Json, ATSAVMediaSurfaceActor* Wall, ATSAVVideoSwitcher* Switcher)
	{
		using namespace TSAVWire;
		Obj Plan;
		if (!FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Json),Plan)) return false;
		auto* Screen=Cast<ATSAVProjection>(Wall);
		auto* Confidence=Cast<ATSAVConfidenceMonitor>(Wall);
		const FString Destination=Key(Wall)+(Screen ? TEXT(" / lens") : TEXT(""));
		int32 Signal=0, Data=0, Power=0, PanelPower=0, PanelData=0;
		TArray<FVector> Motors;
		MotorPoints(Wall,Motors);
		TSet<int32> Routed;
		for (const auto& Value : List(Child(Child(Plan,TEXT("state")),TEXT("cable")),TEXT("runs")))
		{
			const auto Run=AsObj(Value);
			const auto To=Child(Run,TEXT("to"));
			const auto IdTo=Text(To,TEXT("id"));
			if (IdTo.StartsWith(Destination+TEXT(" / Motor ")))
			{
				const int32 Index=Motors.IndexOfByPredicate([&](const FVector& Point){return ReadPt(To).Equals(Point,.05);});
				const auto Leads=List(Run,TEXT("cables"));
				if (Index==INDEX_NONE || Routed.Contains(Index) || IdTo!=Destination+FString::Printf(TEXT(" / Motor %d"),Index+1) ||
					Leads.Num()!=1 || Text(AsObj(Leads[0]),TEXT("profile"))!=TEXT("custom")) return false;
				Routed.Add(Index);
				continue;
			}
			if (IdTo!=Destination) continue;
			if (Screen && !ReadPt(To).Equals(Screen->LensWorld(),.05)) return false;
			if (Confidence && !ReadPt(To).Equals(Confidence->CableWorld(),.05)) return false;
			for (const auto& Cable : List(Run,TEXT("cables")))
			{
				const auto Lead=AsObj(Cable);
				const FString Profile=Text(Lead,TEXT("profile"));
				if (Profile==TEXT("sdi3b"))
				{
					if (Text(Child(Run,TEXT("from")),TEXT("id"))!=Key(Switcher) ||
						!Text(Lead,TEXT("fromPort")).Contains(Wall->VideoBusName.ToString())) return false;
					++Signal;
				}
				if (Profile==TEXT("cat6")) ++Data;
				if (Profile==TEXT("nova") || Profile==TEXT("nova5")) ++PanelData;
				if (Profile==TEXT("true1")) ++PanelPower;
				if (Profile==((Screen || Confidence) ? TEXT("ac") : TEXT("soc"))) ++Power;
			}
		}
		if (auto* LED=Cast<ATSAVLEDWall>(Wall))
			if (PanelData!=LED->PanelLinks.Num() || PanelPower!=PanelData) return false;
		return Signal==1 && (Confidence || Data==1) && Power==1 && Routed.Num()==Motors.Num();
	}

	static bool ValidateConfidence(UWorld* World,const FString& Directory)
	{
		auto* Project=World->GetGameInstance()->GetSubsystem<UTSAVProjectSubsystem>();
		FTSAVEventLayout L;
		FString Reason;
		for (int32 Count : {1,2})
		{
			const bool Dual=Count==2;
			FTSAVEventOptions O;
			O.bAudio=O.bLighting=false;
			O.bVideo=O.bAdvanced=Dual;
			auto& V=O.Video;
			if (V.ConfidenceCount!=0) return Failure(TEXT("Confidence monitors must be opt-in"));
			V.ConfidenceCount=3;
			if (FTSAVEventBuilder::Plan(O,L,Reason)) return Failure(TEXT("Allowed a third confidence display"));
			V.ConfidenceCount=Count;
			V.ConfidenceInches=Dual ? 65.f : 55.f;
			V.ConfidenceOutput[1]=1;
			if (!FTSAVEventBuilder::Plan(O,L,Reason) || L.ConfidencePositions.Num()!=Count)
				return Failure(TEXT("Confidence layout ")+Reason);
			const double Lip=-L.StageDepthCm*.5;
			const FVector2D Stair(Lip-O.Stage.Steps*FTSAVStagePlan::TreadCm*.5,(L.StageWidthCm-O.Stage.StairWidth)*.5);
			if (FTSAVEventBuilder::MoveConfidence(O,L,0,FVector2D::ZeroVector) ||
				FTSAVEventBuilder::MoveConfidence(O,L,0,Stair) ||
				(Dual && FTSAVEventBuilder::MoveConfidence(O,L,0,FVector2D(L.ConfidencePositions[1]))))
				return Failure(TEXT("A confidence monitor overlapped the stage, stairs or another monitor"));
			TArray<FVector> Pins;
			for (int32 I=0;I<Count;++I)
			{
				const FVector Auto=L.ConfidencePositions[I];
				if (Auto.X+ATSAVConfidenceMonitor::SizeCm(V.ConfidenceInches).X*.5>Lip-L.StageHeightCm || !FMath::IsNearlyEqual(Auto.Z,O.FloorSurfaceCm(),.01))
					return Failure(TEXT("Confidence display must start on the floor in front of the stage"));
				const FVector Pin(Lip-155.,Dual ? (I ? 120. : -120.) : -55.,O.FloorSurfaceCm());
				if (!FTSAVEventBuilder::MoveConfidence(O,L,I,FVector2D(Pin),&Reason) ||
					!FTSAVEventBuilder::Plan(O,L,Reason) || !L.MovedConfidence.Contains(I) ||
					!L.ConfidencePositions[I].Equals(Pin,.02))
					return Failure(TEXT("Confidence pin did not survive replanning ")+Reason);
				Pins.Add(Pin);
			}
			if (FTSAVEventBuilder::MoveCamera(O,L,0,FVector2D(Pins[0])))
				return Failure(TEXT("Camera allowed through a confidence monitor"));

			const FString Name=Dual ? TEXT("Dual confidence") : TEXT("Solo confidence");
			const FString File=FPaths::ConvertRelativePathToFull(Directory/(Name+TEXT(".tsav")));
			Project->NewProject(Name);
			if (!FTSAVEventBuilder::Build(World,O,L,Reason)) return Failure(Name+TEXT(" build ")+Reason);
			ATSAVVideoSwitcher* Router=nullptr;
			TArray<ATSAVConfidenceMonitor*> Monitors;
			TArray<ATSAVLEDWall*> Sides;
			auto InspectMonitors=[&]()
			{
				Router=UTSAVSwitcherWidget::FindRouter(World);
				if (!Router) return Failure(TEXT("Confidence display has no router"));
				Sides.Reset();
				for (TActorIterator<ATSAVLEDWall> It(World);It;++It) Sides.Add(*It);
				if (Sides.Num()!=(Dual ? 2 : 0)) return Failure(TEXT("Confidence displays changed side screen count"));
				Monitors.Init(nullptr,Count);
				for (TActorIterator<ATSAVConfidenceMonitor> It(World);It;++It)
				{
					const int32 I=Pins.IndexOfByPredicate([&](const FVector& Pos){return It->GetActorLocation().Equals(Pos,.02);});
					if (I==INDEX_NONE || Monitors[I] || It->GetDiagonalInches()!=V.ConfidenceInches ||
						It->GetVideoSwitcher()!=Router || It->VideoBusName!=V.ConfidenceBus(I) ||
						It->GetActorForwardVector().X<.99 || !CheckScreenFeeds(Project->PlanJson,*It,Router))
						return Failure(TEXT("Confidence position, size, orientation, route or SDI and power pre-run"));
					Monitors[I]=*It;
				}
				if (Monitors.Contains(nullptr)) return Failure(TEXT("Lost confidence monitor"));
				auto* Program=Router->GetOutputTexture(TEXT("Program"));
				auto* Preview=Router->GetOutputTexture(TEXT("Preview"));
				const auto PgmId=Router->GetBusInputId(TEXT("Program"));
				const auto PvwId=Router->GetBusInputId(TEXT("Preview"));
				auto Matches=[&](UTexture* Live,UTexture* Next)
				{
					for (auto* Side:Sides) if (Side->GetDisplayedVideoTexture()!=Live) return false;
					return Monitors[0]->GetDisplayedVideoTexture()==Live && (!Dual || Monitors[1]->GetDisplayedVideoTexture()==Next);
				};
				if (!Program || !Preview || Program==Preview || !Matches(Program,Preview) ||
					!Router->SetBusInput(TEXT("Preview"),PgmId) || !Matches(Program,Program) ||
					!Router->SetBusInput(TEXT("Preview"),PvwId) || !Matches(Program,Preview) ||
					!Router->SetBusInput(TEXT("Program"),PvwId) || !Matches(Preview,Preview) ||
					!Router->SetBusInput(TEXT("Program"),PgmId) || !Matches(Program,Preview))
					return Failure(TEXT("Confidence Program and Preview switching affected unrelated outputs"));
				return true;
			};
			if (!InspectMonitors() || !Project->SaveProject(File) || !Project->LoadProject(File) || !InspectMonitors())
				return Failure(Name+TEXT(" save / reload"));
			if (!Dual) continue;
			if (!UTSAVSwitcherWidget::ValidateConfidenceNotes(Router,Monitors[1]))
				return Failure(TEXT("Speaker notes input or independent display routing"));
			const auto Input=Router->GetBusInputId(TEXT("Program"));
			if (!UTSAVSwitcherWidget::RouteConfidenceInput(Router,Monitors[1],Input))
				return Failure(TEXT("Could not select a direct confidence input"));
			const FName Direct=Monitors[1]->VideoBusName;
			if (!Project->SaveProject(File) || !Project->LoadProject(File)) return Failure(TEXT("Direct confidence reload"));
			Router=UTSAVSwitcherWidget::FindRouter(World);
			ATSAVConfidenceMonitor* ReturnDisplay=nullptr;
			for (TActorIterator<ATSAVConfidenceMonitor> It(World);It;++It)
				if (It->GetActorLocation().Equals(Pins[1],.02)) ReturnDisplay=*It;
			if (!Router || !ReturnDisplay || ReturnDisplay->VideoBusName!=Direct || ReturnDisplay->GetVideoSwitcher()!=Router ||
				Router->GetBusInputId(Direct)!=Input || !ReturnDisplay->GetDisplayedVideoTexture())
				return Failure(TEXT("Direct confidence input or position did not persist"));
			auto* Picture=ReturnDisplay->GetDisplayedVideoTexture();
			Router->Cut();
			if (Router->GetOutputTexture(TEXT("Program"))==Picture || ReturnDisplay->GetDisplayedVideoTexture()!=Picture)
				return Failure(TEXT("A live cut changed a directly routed confidence monitor"));
		}
		UE_LOG(LogTSAVPrevisRuntime,Display,TEXT("TSAV_CONFIDENCE_PASS solo=1 dual=1 pins=1 stairs=1 program=1 preview=1 direct=1 notes=1 cables=1 reload=1"));
		return true;
	}

	static bool InspectBackdrop(UWorld* World, const FTSAVEventOptions& O, const FTSAVEventLayout& L, const FString& PlanJson)
	{
		const auto& Spec=O.Backdrop;
		auto* Switcher=UTSAVSwitcherWidget::FindRouter(World);
		ATSAVLEDWall* Back=nullptr;
		TArray<ATSAVMediaSurfaceActor*> Sides;
		for (TActorIterator<ATSAVLEDWall> It(World); It; ++It)
		{
			auto* Meta=It->FindComponentByClass<UTSAVSceneObjectComponent>();
			if (!Meta) continue;
			if (Meta->DisplayName.ToString()==TEXT("Stage LED backdrop"))
			{
				if (Back) return Failure(TEXT("Duplicate stage LED backdrop"));
				Back=*It;
			}
			else Sides.Add(*It);
		}
		for (TActorIterator<ATSAVProjection> It(World); It; ++It) Sides.Add(*It);
		if (!Switcher || !Back || Sides.Num()+1!=L.ScreenCount || Back->GetVideoSwitcher()!=Switcher ||
			Back->VideoBusName!=Spec.Output || !Back->GetActorLocation().Equals(L.BackdropLocation,.05) ||
			Back->GetActorForwardVector().X>-.999)
			return Failure(TEXT("Backdrop identity, position or switcher output"));
		if (Back->GetWallResolutionPixels()!=Spec.Resolution() || !Back->IsCanvasMappingValid() ||
			Back->bFlown!=Spec.bFlown || Back->bUseFantekTowers!=Spec.bUseFantekTowers ||
			!FMath::IsNearlyEqual(Back->GetEffectivePanelWidthCm(),Spec.PanelWidthCm) ||
			!FMath::IsNearlyEqual(Back->GetEffectivePanelHeightCm(),Spec.PanelHeightCm))
			return Failure(TEXT("Backdrop cabinet, support or pixel resolution"));
		const auto* Support=Cast<ATSAVBackdropWall>(Back);
		if (!Support || (Spec.bFlown && (Support->GetHeaderRig().Picks!=Spec.HeaderRig.Picks ||
			Support->GetHeaderRig().bBlack!=Spec.HeaderRig.bBlack ||
			Support->GetHeaderRig().Motor!=Spec.HeaderRig.Motor || Support->GetHeaderRig().SKU!=Spec.HeaderRig.SKU)))
			return Failure(TEXT("Stage backdrop rig settings lost"));
		if (O.bAdvanced && (Back->ColumnSeamAnglesDegrees!=Spec.ColumnSeamAnglesDegrees ||
			Back->PanelBends!=Spec.PanelBends ||
			Back->RowSeamAnglesDegrees!=Spec.RowSeamAnglesDegrees ||
			Back->ColumnInternalCurveEnabled!=Spec.ColumnInternalCurveEnabled ||
			Back->ColumnInternalCurveAngleADegrees!=Spec.ColumnInternalCurveAngleADegrees ||
			Back->ColumnInternalCurveAngleBDegrees!=Spec.ColumnInternalCurveAngleBDegrees ||
			Back->RowIgnoreInternalColumnCurves!=Spec.RowIgnoreInternalColumnCurves ||
			Back->PanelEdgeStyles!=Spec.PanelEdgeStyles || Back->PanelLinks.Num()!=Spec.Columns*Spec.Rows-1 ||
			Back->CanvasPosition!=Spec.CanvasPosition || Back->CanvasResolution!=Spec.CanvasResolution ||
			!Back->bUseCanvasMapping || Back->PanelsPerCircuit!=Spec.PanelsPerCircuit))
			return Failure(TEXT("Backdrop lost curves, seam angles, cutout, circuit or mapping data"));
		auto* Mesh=Back->FindComponentByClass<UProceduralMeshComponent>();
		if (!Mesh || !Mesh->IsVisible()) return Failure(TEXT("Missing visible backdrop mesh"));
		TArray<FVector2D> Path;
		const FBox Predicted=ATSAVLEDWall::MeasureWall(Spec,Path);
		const FBox Generated=Mesh->CalcBounds(FTransform::Identity).GetBox();
		const FBox WorldBox=Generated.TransformBy(Back->GetActorTransform());
		if (!Back->bAudienceOrder) return Failure(TEXT("Backdrop lost audience column order"));
		if (!O.bAdvanced)
		{
			// On a flat stage wall UV zero must be at audience left, also
			// after restoring the project or undoing the entire build.
			const auto* Surface=Mesh->GetProcMeshSection(0);
			if (!Surface || Surface->ProcVertexBuffer.IsEmpty()) return Failure(TEXT("No backdrop video face"));
			for (const auto& Vertex:Surface->ProcVertexBuffer)
			{
				const double Y=Back->GetActorTransform().TransformPosition(Vertex.Position).Y;
				const double ExpectedU=(Y-WorldBox.Min.Y)/WorldBox.GetSize().Y;
				if (FMath::Abs(Vertex.UV0.X-ExpectedU)>.002) return Failure(TEXT("Mirrored backdrop video"));
			}
		}
		if (Spec.OnDeck() && (!WorldBox.Min.Equals(L.BackdropBounds.Min,.1) || !WorldBox.Max.Equals(L.BackdropBounds.Max,.1)))
			return Failure(TEXT("Backdrop generated outside planned deck envelope"));
		if (!Predicted.IsValid || !Generated.Min.Equals(Predicted.Min,.1) || !Generated.Max.Equals(Predicted.Max,.1))
			return Failure(FString::Printf(TEXT("Backdrop bounds predicted %s to %s, generated %s to %s"),
				*Predicted.Min.ToString(),*Predicted.Max.ToString(),*Generated.Min.ToString(),*Generated.Max.ToString()));
		for (auto* Side : Sides)
		{
			const double Offset=L.StageWidthCm*.5+L.WingCm+L.ScreenWidthCm*.5;
			if (FMath::Abs(FMath::Abs(Side->GetActorLocation().Y)-Offset)>.05 || Side->VideoBusName!=TEXT("Program") ||
				Side->GetVideoSwitcher()!=Switcher)
				return Failure(TEXT("Backdrop changed side screen spacing, width or routing"));
			if (O.Video.bProjection)
			{
				auto* Screen=Cast<ATSAVProjection>(Side);
				const auto& P=O.Video.Projection;
				const FVector Origin(0,Side->GetActorLocation().Y,O.Video.ProjectionBottomCm+P.Height*.5);
				if (!Screen || !Screen->GetActorLocation().Equals(Origin,.05) || !Screen->GetSpec().bLegs ||
					!FMath::IsNearlyEqual(Screen->GetSpec().Width,P.Width,.05f) ||
					!FMath::IsNearlyEqual(Screen->GetSpec().Height,P.Height,.05f) ||
					Screen->GetSpec().bGuide!=P.bGuide || !Screen->LensWorld().Equals(Origin+P.Lens(),.05) ||
					(O.Video.Placement==ETSAVWallPlacement::HouseRight && Origin.Y<0) ||
					(P.bRear ? L.DrapeX : L.StageDepthCm*.5+L.ApronCm)<P.Distance+66 ||
					!CheckScreenFeeds(PlanJson,Screen,Switcher))
					return Failure(TEXT("Projection image, lens, throw clearance or feeds"));
			}
			else
			{
				auto* Wall=Cast<ATSAVLEDWall>(Side);
				if (!Wall || !FMath::IsNearlyEqual(Wall->Columns*Wall->GetEffectivePanelWidthCm(),L.ScreenWidthCm,.05f))
					return Failure(TEXT("Side LED width or type"));
			}
		}
		if (O.Video.bProjection)
		{
			int32 Frames=0,Projectors=0;
			const auto Snapshot=World->GetGameInstance()->GetSubsystem<UTSAVPlanningSubsystem>()->Snapshot();
			for (const auto& Item : Snapshot->GetArrayField(TEXT("devices")))
			{
				const auto Key=Item->AsObject()->GetStringField(TEXT("key"));
				if (Key.StartsWith(TEXT("screen:"))) ++Frames;
				if (Key.StartsWith(TEXT("projector:"))) ++Projectors;
			}
			if (Frames!=Sides.Num() || Projectors!=Frames) return Failure(TEXT("Projection inventory mismatch"));
		}
		if (!CheckScreenFeeds(PlanJson,Back,Switcher)) return Failure(TEXT("Backdrop SDI, data or power pre-run"));
		// The backdrop must publish its own input changes and retain its picture across a Program cut.
		const FName Bus=Spec.Output;
		const auto PgmId=Switcher->GetBusInputId(TEXT("Program"));
		const auto AuxId=Switcher->GetBusInputId(Bus);
		auto* Pgm=Switcher->GetOutputTexture(TEXT("Program"));
		auto* Preview=Switcher->GetOutputTexture(TEXT("Preview"));
		auto* Aux=Switcher->GetOutputTexture(Bus);
		if (!Aux || !Pgm || !Preview || Aux==Pgm || Aux==Preview || Pgm==Preview ||
			!Switcher->Inputs.ContainsByPredicate([&](const FTSAVVideoInput& Input)
			{
				return Input.InputId==AuxId && Input.Kind!=ETSAVVideoInputKind::CameraFeed;
			})) return Failure(TEXT("Backdrop must start with a stage graphic independent of both camera feeds"));
		auto Match=[&](UTexture* Center,UTexture* Outboard)
		{
			for (auto* Side : Sides) if (Side->GetDisplayedVideoTexture()!=Outboard) return false;
			return Back->GetDisplayedVideoTexture()==Center;
		};
		if (!Match(Aux,Pgm) ||
			!Switcher->SetBusInput(Bus,PgmId) || !Match(Pgm,Pgm) ||
			!Switcher->SetBusInput(Bus,AuxId) || !Match(Aux,Pgm)) return Failure(TEXT("Backdrop Aux independence"));
		Switcher->Cut();
		if (!Match(Aux,Preview)) return Failure(TEXT("Side screens failed to take Preview or backdrop followed Program"));
		Switcher->Cut();
		return Match(Aux,Pgm) || Failure(TEXT("Program cut affected the independent backdrop"));
	}

	static bool ValidateDeckFootprint()
	{
		FTSAVEventOptions O;
		auto& B=O.Backdrop;
		if (!B.OnDeck() || B.SetbackCm!=0) return Failure(TEXT("Expected default backdrop on deck at rear edge"));
		B.bEnabled=true;
		FTSAVEventLayout L;
		FString Error;
		for(bool Smooth : {false,true})
			for(float Bend : {0.f,-6.f,6.f})
			{
				B.Bend(Bend,Smooth);
				if (!FTSAVEventBuilder::Plan(O,L,Error)) return Failure(TEXT("Deck sizing ")+Error);
				const auto& Box=L.BackdropBounds;
				if (!Box.IsValid || FMath::Abs(Box.Max.X-L.StageDepthCm*.5)>.01 || Box.Min.X<-L.StageDepthCm*.5-.01 ||
					FMath::Abs(Box.GetCenter().Y)>.01 || Box.GetSize().Y>L.StageWidthCm+.01 || FMath::Abs(Box.Min.Z-L.StageHeightCm)>.01)
					return Failure(TEXT("Flat, smooth or faceted backdrop outside stage"));
			}
		B.Bend(0,false);
		B.Resize(20,5);
		O.StageWidthCm=609.6f;
		if (FTSAVEventBuilder::Plan(O,L,Error)) return Failure(TEXT("Oversize backdrop accepted"));
		O.StageWidthCm=0;
		O.StageDepthCm=365.76f;
		B.SetbackCm=365.76f;
		if (FTSAVEventBuilder::Plan(O,L,Error)) return Failure(TEXT("Backdrop inset outside deck accepted"));
		O.StageDepthCm=0;
		if (!FTSAVEventBuilder::Plan(O,L,Error) || L.StageWidthCm<L.BackdropFaceWidthCm-.01f || L.BackdropBounds.Min.X<-L.StageDepthCm*.5-.01)
			return Failure(TEXT("Automatic deck growth for LED backdrop ")+Error);
		B.PanelBends.SetNum(B.Columns*B.Rows);
		B.PanelBends[21].bEnabled=true;
		B.PanelBends[21].Yaw=10.25f;
		if (FTSAVEventBuilder::Plan(O,L,Error)) return Failure(TEXT("Off-step cabinet angle accepted"));
		B.PanelBends[21].Yaw=10.5f;
		B.PanelEdgeStyles.Init(ETSAVLEDPanelEdgeStyle::Square,B.Columns*B.Rows);
		B.PanelEdgeStyles[22]=ETSAVLEDPanelEdgeStyle::Disabled;
		B.Resize(16,6);
		if (!B.PanelBends[17].bEnabled || B.PanelBends[17].Yaw!=10.5f || B.PanelBends[21].bEnabled ||
			B.PanelEdgeStyles[18]!=ETSAVLEDPanelEdgeStyle::Disabled || B.PanelEdgeStyles[22]!=ETSAVLEDPanelEdgeStyle::Square)
			return Failure(TEXT("Custom angles or openings moved on resize"));
		return true;
	}

	static bool ValidateBackdrop(UWorld* World, const FString& Directory)
	{
		auto* Project=World->GetGameInstance()->GetSubsystem<UTSAVProjectSubsystem>();
		auto* History=World->GetGameInstance()->GetSubsystem<UTSAVCommandSubsystem>();
		FString Reason;
		FTSAVEventLayout L;
		FTSAVEventOptions Invalid;
		if (!ValidateDeckFootprint()) return false;
		if (!ATSAVBackdropWall::ValidateBackdropRig(World,Reason)) return Failure(TEXT("Backdrop support ")+Reason);
		Invalid.Video.SideOffsetCm=-10;
		if (FTSAVEventBuilder::Plan(Invalid,L,Reason)) return Failure(TEXT("Negative side offset accepted"));
		Invalid.Video.SideOffsetCm=0;
		Invalid.Video.bProjection=true;
		Invalid.Video.Projection.Distance=-1.f;
		if (FTSAVEventBuilder::Plan(Invalid,L,Reason)) return Failure(TEXT("Negative projector throw accepted"));
		Invalid.Video.bProjection=false;
		if (!FTSAVEventBuilder::Plan(Invalid,L,Reason)) return Failure(TEXT("Hidden projection field blocked LED"));
		Invalid.Backdrop.bEnabled=true;
		Invalid.Backdrop.PanelResolutionX=0;
		if (FTSAVEventBuilder::Plan(Invalid,L,Reason)) return Failure(TEXT("Zero backdrop resolution accepted"));
		Invalid.Backdrop.PanelResolutionX=128;
		Invalid.Backdrop.SetbackCm=-20;
		if (FTSAVEventBuilder::Plan(Invalid,L,Reason)) return Failure(TEXT("Negative backdrop setback accepted"));
		Invalid.Backdrop.SetbackCm=0;
		Invalid.Backdrop.bUseCanvasMapping=true;
		Invalid.Backdrop.CanvasResolution=FIntPoint(640,360);
		if (FTSAVEventBuilder::Plan(Invalid,L,Reason)) return Failure(TEXT("Undersized backdrop processor canvas accepted"));
		Invalid.Backdrop.bUseCanvasMapping=false;
		Invalid.Backdrop.PanelEdgeStyles.Init(ETSAVLEDPanelEdgeStyle::Disabled,Invalid.Backdrop.Columns*Invalid.Backdrop.Rows);
		if (FTSAVEventBuilder::Plan(Invalid,L,Reason)) return Failure(TEXT("Empty backdrop accepted"));

		// Leave the backdrop-only trial active for the still-input check below.
		for (int32 Trial : {0,1,3,4,2})
		{
			FTSAVEventOptions O;
			O.bLighting=O.bAudio=false;
			O.bAdvanced=Trial!=0 && Trial!=3;
			O.bVideo=Trial!=2;
			O.bDrape=true;
			O.Video.bProjection=Trial>=3;
			if (Trial==4)
			{
				O.Video.Placement=ETSAVWallPlacement::HouseRight;
				O.Video.Columns=0; // Inactive cabinet fields cannot block projection.
				O.Video.Projection.bRear=O.Video.Projection.bGuide=true;
				O.Video.Projection.Width=420;
				O.Video.Projection.Height=236.25f;
				O.Video.Projection.Distance=650;
				O.Video.ProjectionBottomCm=125;
			}
			auto& B=O.Backdrop;
			B.bEnabled=true;
			if (O.bAdvanced)
			{
				B.Output=O.bVideo ? TEXT("Aux 1") : TEXT("Aux 2");
				B.Resize(10,5);
				B.PanelWidthCm=55;
				B.PanelHeightCm=45;
				B.PanelResolutionX=176;
				B.PanelResolutionY=144;
				B.PanelsPerCircuit=5;
				B.SetbackCm=35;
				B.BottomCm=20;
				B.bFlown=Trial==1;
				B.HeaderRig.Picks=3;
				B.HeaderRig.bBlack=false;
				B.bUseCanvasMapping=true;
				B.CanvasResolution=FIntPoint(2048,1080);
				B.CanvasPosition=FIntPoint(48,72);
				B.Bend(-3.f,true);
				B.ColumnSeamAnglesDegrees.Init(1.f,B.Columns-1);
				B.RowSeamAnglesDegrees.Init(1.5f,B.Rows-1);
				B.RowIgnoreInternalColumnCurves.Init(false,B.Rows);
				B.RowIgnoreInternalColumnCurves[0]=true;
				B.PanelEdgeStyles.Init(ETSAVLEDPanelEdgeStyle::Square,B.Columns*B.Rows);
				B.PanelEdgeStyles[0]=ETSAVLEDPanelEdgeStyle::Disabled;
				B.PanelEdgeStyles[B.Columns-1]=ETSAVLEDPanelEdgeStyle::RoundTopRight;
				B.PanelBends.SetNum(B.Columns*B.Rows);
				auto& Custom=B.PanelBends[B.Columns*2+3];
				Custom.bEnabled=true;
				Custom.Yaw=5.5f;
				Custom.Pitch=-2.5f;
				Custom.CurveA=4.f;
				Custom.CurveB=-1.5f;
			}
			FTSAVEventLayout Base;
			if (!FTSAVEventBuilder::Plan(O,Base,Reason)) return Failure(TEXT("Backdrop plan ")+Reason);
			O.Video.SideOffsetCm=O.bVideo ? 120.f : 0.f;
			const FString Name=FString::Printf(TEXT("Backdrop %d"),Trial);
			Project->NewProject(Name);
			if (!FTSAVEventBuilder::Build(World,O,L,Reason)) return Failure(Name+TEXT(" ")+Reason);
			if (L.ScreenCount!=(Trial==4 ? 2 : O.bVideo ? 3 : 1) || L.CameraCount!=2 || !L.BackdropBounds.IsValid || L.BackdropPath.Num()<2 ||
				FMath::Abs(L.BackdropBounds.GetCenter().Y)>.1 ||
				FMath::Abs(L.BackdropBounds.Min.Z-L.StageHeightCm-(B.OnDeck()?0:B.BottomCm))>.1 ||
				L.DrapeX<=L.BackdropBounds.Max.X || (B.OnDeck() ?
					FMath::Abs(L.BackdropBounds.Max.X-L.StageDepthCm*.5+B.SetbackCm)>.1 :
					L.BackdropLocation.X<L.StageDepthCm*.5+B.SetbackCm) ||
				!L.BackdropLocation.Equals(Base.BackdropLocation,.05) ||
				!FMath::IsNearlyEqual(L.WingCm-Base.WingCm,O.Video.SideOffsetCm,.05f))
				return Failure(TEXT("Backdrop centering, drape clearance or outboard offset"));
			auto Check=[&]{return InspectBackdrop(World,O,L,Project->PlanJson);};
			if (!Check()) return false;
			if (!History->Undo() || ObjectCount(World) || !History->Redo() || !Check()) return Failure(Name+TEXT(" undo/redo"));
			const FString File=FPaths::ConvertRelativePathToFull(Directory / (Name+TEXT(".tsav")));
			if (!Project->SaveProject(File) || !Project->LoadProject(File) || !Check()) return Failure(Name+TEXT(" reload"));
			if (Trial==0)
			{
				TActorIterator<ATSAVBackdropWall> Target(World);
				if (!Target || !UTSAVLEDWallConfiguratorWidget::ValidateStageEdits(*Target,Reason))
					return Failure(TEXT("Backdrop edit ")+Reason);
			}
		}
		UE_LOG(LogTSAVPrevisRuntime,Display,TEXT("TSAV_PROJECTION_SIDES_PASS quick=1 advanced=1 front=1 rear=1 single=1 dual=1 program=1 cables=1 inventory=1 history=1 reload=1"));
		UE_LOG(LogTSAVPrevisRuntime,Display,TEXT("TSAV_DECK_BACKDROP_PASS flat=1 smooth=1 faceted=1 resize=1 bends=1 reload=1 edits=1"));
		// Exercise the same image decoder and input persistence used by the file picker.
		auto* Switcher=UTSAVSwitcherWidget::FindRouter(World);
		if (!Switcher) return Failure(TEXT("Missing backdrop router"));
		TArray<FColor> Pixels;
		Pixels.Init(FColor(80,120,200,255),64*32);
		for(const TCHAR* FileName : {TEXT("Stage test.png"),TEXT("Stage test.jpg")})
		{
			const FString Asset=FPaths::ConvertRelativePathToFull(Directory/FileName);
			if (!FImageUtils::SaveImageByExtension(*Asset,FImageView(Pixels.GetData(),64,32)))
				return Failure(TEXT("Write reference still"));
			const auto Input=Switcher->AddStillInput(Asset,Reason);
			const FName Bus=TEXT("Aux 2");
			if (!Input.IsValid() || !Switcher->SetBusInput(Bus,Input) || Switcher->AddStillInput(Asset,Reason)!=Input)
				return Failure(TEXT("Load backdrop still ")+Reason);
			const FString File=FPaths::ConvertRelativePathToFull(Directory/TEXT("Backdrop still.tsav"));
			if(!Project->SaveProject(File) || !Project->LoadProject(File))
				return Failure(TEXT("Still show reload"));
			Switcher=UTSAVSwitcherWidget::FindRouter(World);
			if (!Switcher || Switcher->GetBusInputId(Bus)!=Input || !Switcher->GetOutputTexture(Bus))
				return Failure(TEXT("Restore still image feed"));
			for(TActorIterator<ATSAVLEDWall> It(World); It; ++It)
				if (It->GetDisplayedVideoTexture()!=Switcher->GetOutputTexture(Bus)) return Failure(TEXT("Still failed to rebind"));
		}
		UE_LOG(LogTSAVPrevisRuntime,Display,TEXT("TSAV_BACKDROP_PASS quick=1 advanced=1 solo=1 offset=1 curves=1 aux=2 cables=1 history=1 reload=1 png=1 jpeg=1"));
		return true;
	}

	static bool CheckMovedUplightFeeds(const FString& Json, const FVector& Position)
	{
		using namespace TSAVWire;
		Obj Plan;
		if (!FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Json),Plan)) return false;
		int32 DMX=0,Power=0;
		for (const auto& Value : List(Child(Child(Plan,TEXT("state")),TEXT("cable")),TEXT("runs")))
		{
			const auto Run=AsObj(Value);
			const auto To=Child(Run,TEXT("to"));
			if (!ReadPt(To).Equals(Position,.05)) continue;
			FVector Prev=ReadPt(Child(Run,TEXT("from")));
			auto Straight=[&Prev](FVector Next)
			{
				const FVector Delta=(Next-Prev).GetAbs();
				Prev=Next;
				return (Delta.X>.05)+(Delta.Y>.05)+(Delta.Z>.05)<=1;
			};
			for (const auto& Via : List(Run,TEXT("via"))) if (!Straight(ReadPt(AsObj(Via)))) return false;
			if (!Straight(Position)) return false;
			for (const auto& Cable : List(Run,TEXT("cables")))
			{
				const FString Profile=Text(AsObj(Cable),TEXT("profile"));
				if (Profile==TEXT("dmx")) ++DMX;
				if (Profile==TEXT("true1")) ++Power;
			}
		}
		return DMX==1 && Power==1;
	}

	static bool CheckCameraCabling(const FString& Json, const TArray<ATSAVCameraActor*>& Feeds, ATSAVVideoSwitcher* Router)
	{
		using namespace TSAVWire;
		Obj Plan;
		if (!FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Json),Plan)) return false;
		const auto Runs=List(Child(Child(Plan,TEXT("state")),TEXT("cable")),TEXT("runs"));
		for (auto* Camera : Feeds)
		{
			const auto Id=Key(Camera);
			int32 SDI=0, AC=0, LAN=0;
			for (const auto& Value : Runs)
			{
				const auto Run=AsObj(Value);
				const auto A=Child(Run,TEXT("from")),B=Child(Run,TEXT("to"));
				const auto From=Text(A,TEXT("id")),To=Text(B,TEXT("id"));
				if (From!=Id && To!=Id) continue;
				// Exercise the same bends the 3D renderer resolves when the
				// riser is moved and raised, including both heads of a PTZ pole.
				const FVector Move(15.,23.,60.96);
				const FVector Start=ReadPt(A)+(From==Id ? Move : FVector::ZeroVector);
				const FVector End=ReadPt(B)+(To==Id ? Move : FVector::ZeroVector);
				FVector Prev=Start;
				auto Straight=[&Prev](const FVector& Next)
				{
					const FVector Delta=(Next-Prev).GetAbs();
					Prev=Next;
					return (Delta.X>.01)+(Delta.Y>.01)+(Delta.Z>.01)<=1;
				};
				for (const auto& Via:List(Run,TEXT("via")))
					if (!Straight(ReadBend(AsObj(Via),0.,A,B,Start,End))) return Failure(TEXT("Detached camera drop"));
				if (!Straight(End)) return Failure(TEXT("Detached camera endpoint"));
				for (const auto& Cable : List(Run,TEXT("cables")))
				{
					const FString Profile=Text(AsObj(Cable),TEXT("profile"));
					if (From==Id && To==Key(Router) && Profile==TEXT("sdi3")) ++SDI;
					if (To==Id && Profile==TEXT("ac")) ++AC;
					if (To==Id && Profile==TEXT("cat6")) ++LAN;
				}
			}
			if (SDI!=1 || AC!=1 || LAN!=int32(Camera->IsPTZ()))
				return Failure(FString::Printf(TEXT("%s cabling SDI=%d AC=%d CAT6=%d"),*Camera->CameraLabel.ToString(),SDI,AC,LAN));
		}
		return true;
	}

	static bool CheckCameraRouting(ATSAVVideoSwitcher* Router, const TArray<ATSAVCameraActor*>& Feeds)
	{
		TArray<FGuid> Inputs;
		for (const auto& Input : Router->Inputs)
		{
			if (Input.Kind!=ETSAVVideoInputKind::CameraFeed) continue;
			const int32 Index=Inputs.Num();
			if (!Feeds.IsValidIndex(Index) || Feeds[Index]->CameraId!=Input.ProviderId || !Input.InputId.IsValid() ||
				Inputs.Contains(Input.InputId)) return Failure(TEXT("Duplicate, missing or misordered camera input"));
			Inputs.Add(Input.InputId);
		}
		if (Inputs.Num()!=Feeds.Num()) return Failure(TEXT("Switcher input count differs from camera count"));
		auto ActiveFeeds=[&]
		{
			for (int32 I=0;I<Feeds.Num();++I)
			{
				const auto* Capture=Feeds[I]->GetSceneCaptureComponent();
				const bool bOnBus=Router->Buses.ContainsByPredicate([&](const FTSAVVideoBus& Bus){return Bus.SelectedInputId==Inputs[I];});
				if (!Capture || Capture->bCaptureEveryFrame!=bOnBus || Capture->bCaptureOnMovement
					|| Capture->IsComponentTickEnabled()!=bOnBus || Capture->ShowFlags.MotionBlur || Capture->ShowFlags.TemporalAA)
					return Failure(FString::Printf(TEXT("Camera %d capture state disagrees with switcher routing"), I+1));
			}
			return true;
		};
		if (!ActiveFeeds()) return false;
		const auto Program=Router->GetBusInputId(TEXT("Program"));
		const auto Preview=Router->GetBusInputId(TEXT("Preview"));
		TSet<UTexture*> Signals;
		for (int32 I=0;I<Feeds.Num();++I)
		{
			if (!Router->SetBusInput(TEXT("Preview"),Inputs[I]) || Router->GetBusInputId(TEXT("Program"))!=Program || !ActiveFeeds())
				return Failure(TEXT("Changing camera on Preview affected Program or capture activity"));
			auto* Texture=Router->GetOutputTexture(TEXT("Preview"));
			if (!Texture || Texture!=Feeds[I]->GetTSAVVideoTexture() || Signals.Contains(Texture))
				return Failure(TEXT("Camera feeds do not have independent Preview textures"));
			Signals.Add(Texture);
		}
		Router->Cut();
		if (!ActiveFeeds() || Router->GetOutputTexture(TEXT("Program"))!=Feeds.Last()->GetTSAVVideoTexture())
			return Failure(TEXT("Could not take final PTZ feed live"));
		Router->Cut();
		return Router->GetBusInputId(TEXT("Program"))==Program && Router->SetBusInput(TEXT("Preview"),Preview) && ActiveFeeds();
	}

	static bool ValidateCameraSupports(UWorld* World, const FString& Directory)
	{
		using V=FTSAVEventVideo;
		FTSAVEventOptions O;
		O.bAudio=O.bLighting=false;
		FTSAVEventLayout L;
		FString Reason;
		auto& Video=O.Video;
		for (bool Advanced : {false,true})
		{
			O.bAdvanced=Advanced;
			Video.Cameras=13;
			if (FTSAVEventBuilder::Plan(O,L,Reason)) return Failure(TEXT("Accepted thirteen camera positions"));
			Video.Cameras=12;
			if (!FTSAVEventBuilder::Plan(O,L,Reason) || L.CameraPositions.Num()!=12)
				return Failure(TEXT("Could not place twelve tripods. ")+Reason);
			for (int32 I=1;I<12;++I) for (int32 J=0;J<I;++J)
				if (FVector2D(L.CameraPositions[I]-L.CameraPositions[J]).GetAbsMax()<121.9)
					return Failure(TEXT("Automatic tripod positions overlap"));
			Video.PTZHeads.Add(0,2);
			if (FTSAVEventBuilder::Plan(O,L,Reason)) return Failure(TEXT("Accepted thirteenth feed on a second PTZ head"));
			Video.Cameras=1;
			Video.PTZHeads.Add(0,3);
			if (FTSAVEventBuilder::Plan(O,L,Reason)) return Failure(TEXT("Accepted three PTZ heads on one pole"));
			Video.PTZHeads.Reset();
			Video.OperatorStairs.Add(0,0);
			if (FTSAVEventBuilder::Plan(O,L,Reason)) return Failure(TEXT("Accepted operator platform without camera riser"));
			Video.OperatorStairs.Reset();
		}

		// Three independently raised tripods exercise the rear, left and right stair
		// edges. Position 4 has a single PTZ and 5 and 10 each have a second head.
		Video.Cameras=10;
		Video.PTZHeads={{3,1},{4,2},{9,2}};
		for (int32 I=0;I<3;++I)
		{
			Video.CameraRisers.Add(I,30.48f*(I+1));
			Video.OperatorStairs.Add(I,I);
		}
		Video.CameraRisers.Add(4,60.96f);
		auto* Project=World->GetGameInstance()->GetSubsystem<UTSAVProjectSubsystem>();
		auto* History=World->GetGameInstance()->GetSubsystem<UTSAVCommandSubsystem>();
		Project->NewProject(TEXT("Camera support review"));
		if (!FTSAVEventBuilder::Build(World,O,L,Reason) || L.CameraPositions.Num()!=10 || Video.FeedCount()!=12)
			return Failure(TEXT("Mixed camera support build failed. ")+Reason);
		for (int32 I=0;I<3;++I)
		{
			const FVector2D Deck=FVector2D(L.CameraPositions[I])-FVector2D(V::RiserSide,0);
			const FVector2D Out=I==0 ? FVector2D(-1,0) : FVector2D(0,I==1 ? -1 : 1);
			const FVector2D Flight=Deck+Out*(V::RiserSide*.5+V::Tread*1.5);
			if (FTSAVEventBuilder::MoveCamera(O,L,3,Deck) || FTSAVEventBuilder::MoveCamera(O,L,3,Flight))
				return Failure(TEXT("Allowed a camera pole to overlap an operator deck or its stairs"));
		}
		TArray<FGuid> SavedIds;
		auto Check=[&](bool bReload)
		{
			for (int32 I=0;I<Video.Cameras;++I)
			{
				const FVector Base(FVector2D(L.CameraPositions[I]),0.);
				const float Rise=Video.CameraRisers.FindRef(I);
				const int32 Heads=Video.PTZHeads.FindRef(I);
				int32 Stands=0, Risers=0, Decks=0;
				for (TActorIterator<ATSAVEventScenery> It(World);It;++It)
				{
					const auto& S=It->GetSettings();
					const auto At=It->GetActorLocation();
					if (S.Kind==ETSAVEventPiece::OperatorDeck && At.Equals(Base-FVector(121.92,0,0),.02))
					{
						if (S.Columns!=I+1 || FMath::Abs(S.Height-Rise)>.01 || S.Width!=V::RiserSide || S.Depth!=S.Width)
							return Failure(TEXT("Operator deck must match camera riser and selected stair side"));
						const FVector Out=I==0 ? FVector(-1,0,0) : FVector(0,I==1 ? -1 : 1,0);
						// Inspect the actual mesh, not just its saved orientation field.
						int32 Treads=0;
						TInlineComponentArray<UInstancedStaticMeshComponent*> Parts(*It);
						for (auto* Mesh : Parts) for (int32 K=0;K<Mesh->GetInstanceCount();++K)
						{
							FTransform Pose;
							if (!Mesh->GetInstanceTransform(K,Pose)) continue;
							const FVector Size=Pose.GetScale3D()*100.;
							if (FVector::DotProduct(Out,Pose.GetLocation())>60.96 &&
								FMath::Abs(FMath::Max(Size.X,Size.Y)-V::StairWidth)<.02 && Size.Z>2.) ++Treads;
						}
						if (Treads!=V::StairSteps(Rise)) return Failure(TEXT("Missing or misdirected operator stairs"));
						++Decks;
					}
					if (S.Kind==ETSAVEventPiece::CameraRiser && At.Equals(Base,.02) && FMath::Abs(S.Height-Rise)<.01) ++Risers;
					if (!At.Equals(Base+FVector(0,0,Rise),.02)) continue;
					if (Heads && S.Kind==ETSAVEventPiece::CameraPole && S.Count==Heads &&
						S.Width==V::PlateSide && S.Depth==S.Width && FMath::Abs(S.Height-205.f)<.01) ++Stands;
					if (!Heads && S.Kind==ETSAVEventPiece::CameraStand) ++Stands;
				}
				if (Stands!=1 || Risers!=int32(Rise>0) || Decks!=int32(I<3))
					return Failure(FString::Printf(TEXT("Camera %d stand, riser or operator deck differs from map"),I+1));
			}
			TArray<ATSAVCameraActor*> Feeds;
			Feeds.Init(nullptr,12);
			for (TActorIterator<ATSAVCameraActor> It(World);It;++It)
			{
				const int32 Number=FCString::Atoi(*It->CameraLabel.ToString().Mid(4));
				if (!Feeds.IsValidIndex(Number-1) || Feeds[Number-1]) return Failure(TEXT("Invalid camera number"));
				Feeds[Number-1]=*It;
				const int32 Index=Number==11 ? 4 : Number==12 ? 9 : Number-1;
				const int32 Heads=Video.PTZHeads.FindRef(Index);
				const double Offset=Heads==2 ? (Number>10 ? 19. : -19.) : 0.;
				if (!It->CameraId.IsValid() || It->IsPTZ()!=(Heads>0) ||
					!It->GetActorLocation().Equals(L.CameraPositions[Index]+FVector(0,Offset,0),.02))
					return Failure(TEXT("PTZ head identity, type or offset changed"));
			}
			if (Feeds.Contains(nullptr)) return Failure(TEXT("Missing camera feed"));
			if (SavedIds.IsEmpty()) for (auto* Feed : Feeds) SavedIds.Add(Feed->CameraId);
			for (int32 I=0;I<Feeds.Num();++I)
				if (Feeds[I]->CameraId!=SavedIds[I]) return Failure(TEXT("Camera identity lost on redo or reload"));
			auto* Router=UTSAVSwitcherWidget::FindRouter(World);
			if (!Router || !CheckCameraCabling(Project->PlanJson,Feeds,Router) || !CheckCameraRouting(Router,Feeds)) return false;
			// Aim both heads on the same pole independently. Never send VISCA during validation.
			if (!bReload)
			{
				Feeds[4]->ApplyPTZ(13,-6,.25f,false);
				Feeds[10]->ApplyPTZ(-29,8,.75f,false);
			}
			return Feeds[4]->PanDegrees==13 && Feeds[4]->TiltDegrees==-6 && Feeds[4]->ZoomNormalized==.25f &&
				Feeds[10]->PanDegrees==-29 && Feeds[10]->TiltDegrees==8 && Feeds[10]->ZoomNormalized==.75f &&
				FMath::IsNearlyEqual(Feeds[4]->FocalLengthMm,23.f) && FMath::IsNearlyEqual(Feeds[10]->FocalLengthMm,61.f);
		};
		const FString File=FPaths::ConvertRelativePathToFull(Directory / TEXT("Camera supports.tsav"));
		if (!Check(false) || !History->Undo() || ObjectCount(World) || !History->Redo() || !Check(false))
			return Failure(TEXT("Camera setup or undo / redo"));
		if (!Project->SaveProject(File) || !Project->LoadProject(File) || !Check(true))
			return Failure(TEXT("Camera support or independent PTZ save / reload"));
		auto Station=[&](int32 Index)
		{
			for (TActorIterator<ATSAVEventScenery> It(World);It;++It)
				if (It->GetSettings().Kind==ETSAVEventPiece::CameraRiser &&
					It->GetActorLocation().Equals(FVector(FVector2D(L.CameraPositions[Index]),0.),.02))
					return FTSAVCameraRiser::Find(*It);
			return FTSAVCameraRiser();
		};
		auto Tripod=Station(0);
		if (!Tripod.Deck || Tripod.Equipment.Num()!=2 ||
			FTSAVCameraRiser::Find(Tripod.Deck).Riser!=Tripod.Riser ||
			!Tripod.Apply(60.96f,2,Reason) || Station(0).StairSide()!=2 ||
			!FMath::IsNearlyEqual(Tripod.Deck->GetSettings().Height,60.96f))
			return Failure(TEXT("Edit selected operator deck and tripod riser. ")+Reason);
		if (!Tripod.Apply(60.96f,INDEX_NONE,Reason) || Station(0).Deck ||
			!History->Undo() || Station(0).StairSide()!=2 || !History->Undo() || !Check(true))
			return Failure(TEXT("Undo tripod resize and operator deck removal. ")+Reason);
		auto Dual=Station(4);
		if (!Dual.Riser || Dual.Deck || Dual.Equipment.Num()!=3 || !Dual.Apply(91.44f,1,Reason) ||
			!History->Undo() || !Check(true) || !History->Redo() || Station(4).StairSide()!=1)
			return Failure(TEXT("Dual PTZ riser resize and add deck undo / redo. ")+Reason);
		const FVector Travel(15,23,0);
		Dual=Station(4);
		auto Pose=Dual.Deck->GetActorTransform();
		Pose.AddToTranslation(Travel);
		if (!History->SetActorTransform(Dual.Deck,Pose,FText::FromString(TEXT("Move operator deck"))) ||
			!Dual.Riser->GetActorLocation().Equals(FVector(FVector2D(L.CameraPositions[4]),0.)+Travel,.02))
			return Failure(TEXT("Operator deck drag left the riser behind"));
		for (AActor* Part:Dual.Equipment)
			if (!FVector2D(Part->GetActorLocation()-Travel).Equals(FVector2D(L.CameraPositions[4])+
				FVector2D(0,Cast<ATSAVCameraActor>(Part) ? (CastChecked<ATSAVCameraActor>(Part)->CameraId==SavedIds[4] ? -19. : 19.) : 0.),.02))
				return Failure(TEXT("Operator deck drag detached a camera or pole"));
		const FString EditedFile=FPaths::ConvertRelativePathToFull(Directory / TEXT("Edited camera riser.tsav"));
		if (!History->Undo() || !Project->SaveProject(EditedFile) || !Project->LoadProject(EditedFile))
			return Failure(TEXT("Edited camera support save / reload"));
		Dual=Station(4);
		if (Dual.StairSide()!=1 || Dual.Equipment.Num()!=3 || Dual.Riser->GetSettings().CameraParts.Num()!=4 ||
			!FMath::IsNearlyEqual(Dual.Deck->GetSettings().Height,91.44f))
			return Failure(TEXT("Edited PTZ support lost a link or deck setting"));
		for (AActor* Part:Dual.Equipment)
			if (FMath::Abs(Part->GetActorLocation().Z-(91.44+(Part->IsA<ATSAVCameraActor>() ? V::CameraHeight : 0.)))>.02)
				return Failure(TEXT("Edited PTZ support lost a camera or pole elevation"));
		UE_LOG(LogTSAVPrevisRuntime,Display,TEXT("TSAV_CAMERA_RISER_EDIT_PASS tripod=1 dualPTZ=1 stairs=1 move=1 history=1 reload=1"));
		UE_LOG(LogTSAVPrevisRuntime,Display,TEXT("TSAV_CAMERA_SUPPORTS_PASS feeds=12 poles=3 operatorDecks=3 stairs=rear,left,right independent=1 cables=1 history=1 reload=1"));
		return true;
	}

	static bool ValidateEdit(UWorld* World,const FString& Directory)
	{
		using namespace TSAVWire;
		auto* Doc=World->GetGameInstance()->GetSubsystem<UTSAVProjectSubsystem>();
		auto* History=World->GetGameInstance()->GetSubsystem<UTSAVCommandSubsystem>();
		Doc->NewProject(TEXT("Editable show"));
		FTSAVEventOptions O;
		O.bAdvanced=true;
		O.Seating={true,10,6,145.f};
		O.Video.CameraRisers.Add(0,60.96f);
		O.Video.OperatorStairs.Add(0,1);
		O.Video.PTZHeads.Add(1,1);
		O.Video.ConfidenceCount=1;
		O.Video.ConfidenceOutput[0]=1;
		O.Audio.JointAnglesDeg={2.5f,3.f,4.f};
		O.Rig.StartUniverse=2;
		O.Backdrop.bEnabled=true;
		O.Backdrop.Bend(-2.f,true);
		FTSAVEventLayout Layout;
		FString Error;
		if (!FTSAVEventBuilder::Build(World,O,Layout,Error)) return Failure(TEXT("Edit setup ")+Error);
		auto* Prop=History->SpawnSceneObject(World,FTransform(FVector(0.,0.,180.)),FText::FromString(TEXT("Hand placed")));
		TActorIterator<ATSAVDMXFixture> Light(World);
		if (!Prop || !Light) return Failure(TEXT("Edit fixtures"));
		const auto PropId=Key(Prop),LightId=Key(*Light);
		Light->CalibrationGain=FLinearColor(.8f,.55f,.9f);
		const FString SVG=TEXT("<svg viewBox=\"0 0 64 64\"><circle cx=\"32\" cy=\"32\" r=\"24\"/></svg>");
		if (!Light->SetIndividualPatchAddress(15,25) || !FTSAVCustomGobo::Replace(Light->CustomGobos,{185,195,TEXT("Dot"),SVG},Error))
			return Failure(TEXT("Edit light patch ")+Error);
		Light->FindComponentByClass<UTSAVSceneObjectComponent>()->DisplayName=FText::FromString(TEXT("My custom fixture"));
		TActorIterator<ATSAVVideoSwitcher> Switcher(World);
		if (!Switcher) return Failure(TEXT("Edit routing"));
		for (TActorIterator<ATSAVLEDWall> It(World);It;++It)
			if (It->GetActorLocation().Y>0 && !It->IsA<ATSAVBackdropWall>())
			{
				// The right wall was customized separately after the initial build.
				It->Columns=O.Video.Columns-1;
				It->PanelResolutionX=112;
				It->PanelEdgeStyles.Init(ETSAVLEDPanelEdgeStyle::Square,It->Columns*It->Rows);
				It->PanelEdgeStyles[0]=ETSAVLEDPanelEdgeStyle::Disabled;
				It->LinkPattern=ETSAVLEDLinkPattern::RowsLeftToRight;
				It->EmissiveStrength=2.f;
				It->RebuildPanelLayout();
				It->SetVideoRoute(*Switcher,TEXT("Preview"));
			}
		Obj Plan;
		if (!FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Doc->PlanJson),Plan)) return Failure(TEXT("Edit plan"));
		auto Cables=Child(Child(Plan,TEXT("state")),TEXT("cable"));
		auto Runs=List(Cables,TEXT("runs"));
		auto Manual=MakeShared<FJsonObject>();
		Manual->SetStringField(TEXT("id"),TEXT("ManualRun"));
		Manual->SetObjectField(TEXT("from"),Child(AsObj(Runs[0]),TEXT("from")).ToSharedRef());
		Manual->SetObjectField(TEXT("to"),Child(AsObj(Runs[0]),TEXT("to")).ToSharedRef());
		Manual->SetArrayField(TEXT("cables"),List(AsObj(Runs[0]),TEXT("cables")));
		Runs.Add(Wrap(Manual)); Cables->SetArrayField(TEXT("runs"),Runs);
		Doc->PlanJson.Reset();
		FJsonSerializer::Serialize(Plan.ToSharedRef(),TJsonWriterFactory<>::Create(&Doc->PlanJson));
		++Doc->PlanRevision;
		const auto File=FPaths::ConvertRelativePathToFull(Directory/TEXT("EditShow.tsav"));
		if (!Doc->SaveProject(File) || !Doc->LoadProject(File)) return Failure(TEXT("Edit project reload"));
		const auto Session=Doc->PlanSession;
		const auto Project=Doc->GetProjectId();
		bool bInferred=false;
		FTSAVEventOptions Draft;
		FTSAVBackdropSpec Right;
		auto Check=[&](int32 Guests,int32 Cameras)
		{
			if (!FTSAVEventBuilder::Read(World,Draft,bInferred) || bInferred || Draft.Guests!=Guests || Draft.Video.Cameras!=Cameras ||
				Draft.Video.CameraRisers.FindRef(0)!=60.96f || Draft.Video.OperatorStairs.FindRef(0)!=1 ||
				Draft.Video.PTZHeads.FindRef(1)!=1 || Draft.Video.ConfidenceOutput[0]!=1 ||
				Draft.Audio.JointAnglesDeg!=O.Audio.JointAnglesDeg || !Draft.bAdvanced || !Draft.Seating.bCustom ||
				Draft.Seating.MaxAcross!=10 || Draft.Backdrop.ColumnInternalCurveEnabled!=O.Backdrop.ColumnInternalCurveEnabled ||
				Draft.StageWidthCm!=0 || Draft.RoomWidthCm!=0 || Doc->GetCurrentProjectPath()!=File ||
				Doc->GetProjectId()!=Project || !Doc->PlanJson.Contains(TEXT("ManualRun"))) return Failure(TEXT("Edit options, identity or manual cable"));
			int32 Lights=0,Props=0,Total=0;
			TArray<ATSAVCameraActor*> Feeds;
			ATSAVVideoSwitcher* Router=nullptr;
			TSet<FString> Seen;
			for (TActorIterator<AActor> It(World);It;++It)
			{
				const FString Id=Key(*It);
				if (Id.IsEmpty()) continue;
				if (Seen.Contains(Id)) return Failure(TEXT("Edit duplicate actor"));
				Seen.Add(Id);
				if (Id==PropId) ++Props;
				if (Id==LightId)
				{
					auto* Fixture=Cast<ATSAVDMXFixture>(*It);
					if (!Fixture || !Fixture->GetFixturePatch() || Fixture->GetFixturePatch()->GetUniverseID()!=15 ||
						Fixture->GetFixturePatch()->GetStartingChannel()!=25 || Fixture->CustomGobos.Num()!=1 ||
						Fixture->CustomGobos[0].SVG!=SVG || !Fixture->CalibrationGain.Equals(FLinearColor(.8f,.55f,.9f),.001f) ||
						It->FindComponentByClass<UTSAVSceneObjectComponent>()->DisplayName.ToString()!=TEXT("My custom fixture"))
						return Failure(TEXT("Edit custom lamp"));
					++Lights;
				}
				if (auto* Piece=Cast<ATSAVEventScenery>(*It);Piece && Piece->GetSettings().Kind==ETSAVEventPiece::Seats) Total+=Piece->GetSettings().Count;
				if (auto* Camera=Cast<ATSAVCameraActor>(*It)) Feeds.Add(Camera);
				if (auto* Mixer=Cast<ATSAVVideoSwitcher>(*It)) Router=Mixer;
				if (auto* Wall=Cast<ATSAVLEDWall>(*It); Wall && Wall->GetActorLocation().Y>0 && !It->IsA<ATSAVBackdropWall>())
				{
					if (Wall->VideoBusName!=TEXT("Preview") || !Wall->GetDisplayedVideoTexture()) return Failure(TEXT("Edited side wall route"));
					if (Wall->Columns!=O.Video.Columns-1 || Wall->PanelResolutionX!=112 || Wall->EmissiveStrength!=2.f ||
						Wall->LinkPattern!=ETSAVLEDLinkPattern::RowsLeftToRight || Wall->PanelEdgeStyles.IsEmpty() ||
						Wall->PanelEdgeStyles[0]!=ETSAVLEDPanelEdgeStyle::Disabled)
						return Failure(TEXT("Edited side wall dimensions, opening, link order or display settings"));
					if (Guests==155 && (!Wall->bUseCanvasMapping || Wall->CanvasPosition!=Right.CanvasPosition ||
						Wall->CanvasResolution!=Right.CanvasResolution || Wall->CabinetPixelOffsets!=Right.CabinetPixelOffsets ||
						Wall->CabinetDataLinks!=Right.CabinetDataLinks))
						return Failure(TEXT("Edited side map and ports"));
					if (Guests==120 && Wall->bUseCanvasMapping) return Failure(TEXT("Side map undo"));
				}
			}
			if (Lights!=1 || Props!=1 || Total!=Guests || Feeds.Num()!=Cameras || !Router ||
				!CheckCameraCabling(Doc->PlanJson,Feeds,Router)) return Failure(TEXT("Edit actor counts or camera cables"));
			return true;
		};
		if (!Check(120,2) || Doc->IsDirty() || History->CanUndo()) return Failure(TEXT("Opening the builder modified a show"));
		Draft.Guests=0;
		if (FTSAVEventBuilder::Update(World,Draft,Layout,Error) || Doc->IsDirty() || History->CanUndo() || !Check(120,2))
			return Failure(TEXT("Edit invalid draft"));
		Draft.Guests=155; Draft.Video.Cameras=3;
		Right=Draft.Video.SideDraft(false,Draft.bAdvanced);
		if (Right.Columns!=O.Video.Columns-1 || Right.PanelResolutionX!=112 || Right.PanelEdgeStyles.IsEmpty() ||
			Right.PanelEdgeStyles[0]!=ETSAVLEDPanelEdgeStyle::Disabled || Right.LinkPattern!=ETSAVLEDLinkPattern::RowsLeftToRight)
			return Failure(TEXT("Restore individual side wall in pixel mapper"));
		Right.bUseCanvasMapping=true;
		Right.CanvasPosition=FIntPoint(22,11);
		Right.CanvasResolution=FIntPoint(1920,1080);
		Right.CabinetDataLinks.Init(FIntPoint::ZeroValue,Right.Columns*Right.Rows);
		Right.CabinetDataLinks[1]=FIntPoint(2,1);
		Right.CabinetDataLinks[2]=FIntPoint(2,2);
		Right.CabinetPixelOffsets.Reset();
		for (int32 I=0;I<Right.Columns*Right.Rows;++I)
			Right.CabinetPixelOffsets.Emplace((Right.Columns-1-I%Right.Columns)*Right.PanelResolutionX,I/Right.Columns*Right.PanelResolutionY);
		Swap(Right.CabinetPixelOffsets[1],Right.CabinetPixelOffsets[2]);
		Draft.Video.RightMap.Read(Right);
		if (!FTSAVEventBuilder::Update(World,Draft,Layout,Error)) return Failure(TEXT("Edit apply ")+Error);
		if (!Check(155,3) || Doc->PlanSession!=Session || !History->Undo() || History->CanUndo() || !Check(120,2) ||
			!History->Redo() || !Check(155,3) || !Doc->SaveProject() || !Doc->LoadProject(File) || !Check(155,3))
			return Failure(TEXT("Edit history or save roundtrip"));
		Doc->EventSetup.Reset();
		if (!FTSAVEventBuilder::Read(World,Draft,bInferred) || !bInferred || Draft.Guests!=155 || Draft.Video.Cameras!=3)
			return Failure(TEXT("Legacy show inference"));
		Doc->NewProject();
		UE_LOG(LogTSAVPrevisRuntime,Display,TEXT("TSAV_EDIT_SHOW_PASS saved=1 patch=1 gobo=1 props=1 cables=1 undo=1 redo=1 legacy=1 sideMap=1"));
		return true;
	}

	static bool Validate(UWorld* World)
	{
		auto* Game = World->GetGameInstance();
		auto* Project = Game->GetSubsystem<UTSAVProjectSubsystem>();
		auto* History = Game->GetSubsystem<UTSAVCommandSubsystem>();
		if (!Project || !History || ObjectCount(World) || Project->IsDirty()) return Failure(TEXT("Expected a fresh, empty session"));
		FTSAVEventOptions Options;
		FTSAVEventLayout Layout;
		FString Message;
		Options.Guests = 0;
		if (FTSAVEventBuilder::Build(World, Options, Layout, Message)) return Failure(TEXT("Accepted zero guests"));
		Options.Guests = 20001;
		if (FTSAVEventBuilder::Plan(Options, Layout, Message)) return Failure(TEXT("Accepted 20001 guests"));
		if (!ValidateLayouts() || !ValidateLightChoices()) return false;
		Options.Guests = 200;
		Options.RoomDepthCm = 500;
		if (FTSAVEventBuilder::Build(World, Options, Layout, Message) || ObjectCount(World) || History->CanUndo())
			return Failure(TEXT("Undersized venue was not rejected atomically"));
		Options={};
		Options.bAdvanced=true;
		Options.Video.PixelsX=0;
		if (FTSAVEventBuilder::Plan(Options,Layout,Message)) return Failure(TEXT("Accepted zero pixels across"));
		Options.Video.PixelsX=160;
		Options.Audio.MainPerSide=32;
		if (FTSAVEventBuilder::Plan(Options,Layout,Message)) return Failure(TEXT("Accepted excessive rig angle"));
		Options={};
		Options.bAdvanced=true;
		Options.Video.PanelPowerFactor=0;
		if (FTSAVEventBuilder::Plan(Options,Layout,Message)) return Failure(TEXT("Accepted zero panel power factor"));
		Options={};
		Options.FOH.bEnabled=true;
		Options.FOH.Depth=120;
		if (FTSAVEventBuilder::Plan(Options,Layout,Message)) return Failure(TEXT("Accepted FOH stage too small for chair"));
		Options.FOH.Depth=243.84f;
		Options.FOH.StairWidth=300;
		if (FTSAVEventBuilder::Plan(Options,Layout,Message)) return Failure(TEXT("Accepted stairs wider than the FOH side"));
		Options.FOH.StairWidth=91.44f;
		Options.FOH.StairPlacement=4;
		if (!FTSAVEventBuilder::Plan(Options,Layout,Message) || Options.FOH.Treads()!=3 || Options.FOH.RearReach()!=96.f)
			return Failure(TEXT("FOH rear stair auto height"));
		const float RearStationX=Layout.DeskX;
		Options.RoomDepthCm=Layout.RoomDepthCm;
		Options.FOH.StairPlacement=0;
		if (!FTSAVEventBuilder::Plan(Options,Layout,Message) || Layout.DeskX+96>RearStationX)
			return Failure(TEXT("FOH rear stair space reservation"));
		Options={};
		for (int32 Invalid : {0,FTSAVFOHStage::MaxTables+1})
		{
			Options.FOH.TableCount=Invalid;
			if (FTSAVEventBuilder::Plan(Options,Layout,Message)) return Failure(TEXT("Invalid floor FOH table count"));
		}
		Options.FOH.SetTableCount(8);
		Options.Desk=ETSAVDeskPosition::HouseLeft;
		if (!FTSAVEventBuilder::Plan(Options,Layout,Message) ||
			Layout.RoomWidthCm*.5f+Layout.DeskY-Options.FOH.TableSpan()*.5f<119.99f)
			return Failure(TEXT("Automatic room did not retain the FOH side aisle"));
		Options.RoomWidthCm=Options.FOH.TableSpan()+230.f;
		if (FTSAVEventBuilder::Plan(Options,Layout,Message)) return Failure(TEXT("Accepted oversized floor FOH"));
		Options.RoomWidthCm=0;
		Options.FOH.bEnabled=true;
		if (!FTSAVEventBuilder::Plan(Options,Layout,Message)) return Failure(TEXT("FOH stage did not grow with table count"));
		Options.FOH.Width-=10.f;
		if (FTSAVEventBuilder::Plan(Options,Layout,Message)) return Failure(TEXT("Accepted FOH table overhang"));
		Options={};
		Options.bDrape=true;
		Options.Drape.Height=-1;
		if (FTSAVEventBuilder::Plan(Options,Layout,Message)) return Failure(TEXT("Accepted invalid drape"));
		Options={};
		Options.bAdvanced=true;
		Options.Video.bFlown=true;
		if (FTSAVEventBuilder::Plan(Options,Layout,Message)) return Failure(TEXT("Accepted towers and flown together"));
		Options={};
		Options.bAdvanced=true;
		Options.Rig.bPerimeter=true;
		Options.Rig.Front=Options.Rig.Rear=0;
		for (int32 N : {0,-1,129})
		{
			Options.Rig.UplightCount=N;
			if (FTSAVEventBuilder::Plan(Options,Layout,Message)) return Failure(TEXT("Accepted invalid number of uplights"));
		}
		Options.RoomDepthCm=4137;Options.RoomWidthCm=2933;
		constexpr double Foot=30.48;
		for (int32 N : {1,4,17,24,128})
		{
			Options.Rig.UplightCount=N;
			if (!FTSAVEventBuilder::Plan(Options,Layout,Message) || Layout.Lights!=N || Layout.Uplights.Num()!=N) return Failure(TEXT("Uplight count or layout failed"));
			const double W=Layout.RoomWidthCm-2*Foot,D=Layout.RoomDepthCm-2*Foot;
			for (int32 K=0; K<N; ++K)
			{
				const auto& P=Layout.Uplights[K];
				const double U=P.Position.Y+W*.5,V=Layout.StageDepthCm*.5+Layout.UpstageCm-Foot-P.Position.X;
				const double Gap=P.Outward.X>0 ? V : P.Outward.Y>0 ? W-U : P.Outward.X<0 ? D-V : U;
				if (FMath::Abs(Gap)>.01 || P.Position.Z!=0. || !P.SurfaceTarget.Equals(P.Position+P.Outward*Foot+FVector(0,0,225),.01))
					return Failure(TEXT("Expected a floor light one foot from its own wall"));
				const double S=P.Outward.X>0 ? U : P.Outward.Y>0 ? W+V : P.Outward.X<0 ? 2*W+D-U : 2*(W+D)-V;
				if (!FMath::IsNearlyEqual(S,(K+.5)*2.*(W+D)/N,.02) || FMath::Min(FMath::Min(U,W-U),FMath::Min(V,D-V))<-.01)
					return Failure(TEXT("Uneven room perimeter coverage"));
			}
		}
		// Keep the perimeter patch intact while moving the upstage wash onto visible cloth.
		struct FWashCase { float Width; bool bFlown; bool bLED; int32 Count; };
		const FWashCase Cases[]={{1200,false,false,1},{1200,true,false,17},{2820,false,false,128},
			{1200,false,true,17},{300,false,true,17}};
		for (const auto& Test : Cases)
		{
			Options.bDrape=true;
			Options.Drape.Width=Test.Width;
			Options.Drape.bFlown=Test.bFlown;
			Options.Drape.Clearance=Test.bFlown ? 140 : 0;
			Options.Backdrop.bEnabled=Test.bLED;
			Options.Rig.UplightCount=Test.Count;
			if (!FTSAVEventBuilder::Plan(Options,Layout,Message) || Layout.Uplights.Num()!=Test.Count)
				return Failure(FString(TEXT("Drape uplight plan failed. "))+Message);
			int32 Left=0,Right=0;
			for (const auto& P : Layout.Uplights)
			{
				if (FMath::Abs(P.Position.Y)>Test.Width*.5) continue;
				if (P.Position.X>=Layout.DrapeX) return Failure(TEXT("Uplight behind the curtain"));
				if (P.Outward.X<=0.) continue;
				if (Test.bLED && (!Layout.BackdropBounds.IsValid ||
					(P.Position.Y>Layout.BackdropBounds.Min.Y-30 && P.Position.Y<Layout.BackdropBounds.Max.Y+30)))
					return Failure(TEXT("Backdrop obscures perimeter uplight"));
				if (P.Position.X<Layout.StageDepthCm*.5+29.9 ||
					!FMath::IsNearlyEqual(Layout.DrapeX-P.Position.X,Foot,.01) ||
					!P.SurfaceTarget.Equals(FVector(Layout.DrapeX,P.Position.Y,Options.Drape.Bottom()+Options.Drape.Height*.5),.01))
					return Failure(TEXT("Uplight clearance or aim failed at curtain"));
				if (!Test.bFlown)
					for (int32 B=0; B<=Options.Drape.Bays(); ++B)
						if (FMath::Abs(P.Position.Y-(B*Test.Width/Options.Drape.Bays()-Test.Width*.5))<47.99)
							return Failure(TEXT("Ground uplight overlaps a drape foot plate"));
				if (P.Position.Y<0.) ++Left; else ++Right;
			}
			if (!Test.bLED && !Left && !Right) return Failure(TEXT("Missing curtain wash"));
			if (Test.bLED && Test.Width==1200 && (!Left || !Right)) return Failure(TEXT("Missing LED side wash"));
			if (Test.bLED && Test.Width==300 && (Left || Right)) return Failure(TEXT("Hidden cloth received uplights"));
		}
		UE_LOG(LogTSAVPrevisRuntime, Display, TEXT("TSAV_DRAPE_WASH_PASS ground=1 flown=1 fullwidth=1 flanks=1 hidden=1"));
		{
			Options.Backdrop.bEnabled=false;
			Options.Drape.Width=1200;
			Options.Rig.UplightCount=2;
			if (!FTSAVEventBuilder::Plan(Options,Layout,Message)) return Failure(Message);
			const auto Color=Layout.Uplights[0].Color;
			const double WallX=Layout.StageDepthCm*.5+Layout.UpstageCm;
			const double WallY=Layout.RoomWidthCm*.5;
			const FVector2D Right(-550,WallY-80.);
			if (!FTSAVEventBuilder::MoveUplight(Options,Layout,0,Right,false,&Message) ||
				!FTSAVEventBuilder::Plan(Options,Layout,Message) ||
				!Layout.Uplights[0].Position.Equals(FVector(Right,0),.01) ||
				!Layout.Uplights[0].SurfaceTarget.Equals(FVector(Right.X,WallY,225),.01))
				return Failure(TEXT("Shift drag did not preserve a free floor position"));
			if (!FTSAVEventBuilder::MoveUplight(Options,Layout,0,FVector2D(WallX-55.,WallY-47.)) ||
				!FTSAVEventBuilder::Plan(Options,Layout,Message) ||
				!Layout.Uplights[0].Position.Equals(FVector(WallX-55.,WallY-Foot,0),.01) ||
				!Layout.Uplights[0].Outward.Equals(FVector::RightVector))
				return Failure(TEXT("Corner drag changed walls or snapped both axes"));
			if (!FTSAVEventBuilder::MoveUplight(Options,Layout,0,Right,true,&Message) ||
				!FTSAVEventBuilder::Plan(Options,Layout,Message)) return Failure(Message);
			if (!Layout.Uplights[0].bManual || !Layout.Uplights[0].Position.Equals(FVector(Right.X,WallY-Foot,0),.01) ||
				!Layout.Uplights[0].Outward.Equals(FVector::RightVector) || !Layout.Uplights[0].Color.Equals(Color))
				return Failure(TEXT("Manual perimeter wall snap, aim or color"));
			if (FTSAVEventBuilder::MoveUplight(Options,Layout,1,Right) ||
				FTSAVEventBuilder::MoveUplight(Options,Layout,1,FVector2D::ZeroVector) ||
				FTSAVEventBuilder::MoveUplight(Options,Layout,1,FVector2D(Layout.DrapeX+5,0)) ||
				FTSAVEventBuilder::MoveUplight(Options,Layout,1,FVector2D(Layout.DrapeX-50,0)) ||
				FTSAVEventBuilder::MoveUplight(Options,Layout,1,FVector2D(Layout.DeskX,Layout.DeskY)) ||
				Options.Rig.UplightMoves.Num()!=1)
				return Failure(TEXT("Accepted a blocked perimeter fixture position"));
			Options.RoomWidthCm+=400;
			if (!FTSAVEventBuilder::Plan(Options,Layout,Message) ||
				!Layout.Uplights[0].Position.Equals(FVector(Right.X,Layout.RoomWidthCm*.5-Foot,0),.01))
				return Failure(TEXT("Moved perimeter light failed to follow the resized wall"));
			if (!FTSAVEventBuilder::MoveUplight(Options,Layout,1,FVector2D(Layout.DrapeX-70,130)) ||
				!FTSAVEventBuilder::Plan(Options,Layout,Message) || !Layout.Uplights[1].bManual ||
				!Layout.Uplights[1].Position.Equals(FVector(Layout.DrapeX-Foot,130,0),.01) ||
				!Layout.Uplights[1].SurfaceTarget.Equals(FVector(Layout.DrapeX,130,Options.Drape.Height*.5),.01))
				return Failure(TEXT("Moved fixture did not target the drape"));
			Options.RoomDepthCm+=600;
			if (!FTSAVEventBuilder::Plan(Options,Layout,Message) ||
				!Layout.Uplights[1].Position.Equals(FVector(Layout.DrapeX-Foot,130,0),.01))
				return Failure(TEXT("Moved fixture lost its drape setback on room resize"));
			Options.Rig.UplightMoves[1]=Options.Rig.UplightMoves[0];
			if (!FTSAVEventBuilder::Plan(Options,Layout,Message) || !Layout.Uplights[0].bManual || Layout.Uplights[1].bManual)
				return Failure(TEXT("Stale fixture override displaced a valid light"));
			Options.Rig.UplightMoves.Reset();
			if (!FTSAVEventBuilder::Plan(Options,Layout,Message) || Layout.Uplights[0].bManual)
				return Failure(TEXT("Perimeter reset failed"));
		}
		const int32 Guests[] = {121, 261, 160, 115, 1, 137, 91, 60, 53, 20000};
		const FString Directory = FPaths::ProjectSavedDir() / TEXT("Automation/Events") / FGuid::NewGuid().ToString();
		if (!ValidateEdit(World,Directory)) return false;
		for (int32 I = 0; I < UE_ARRAY_COUNT(Guests); ++I)
		{
			Options = {};
			Options.Preset = static_cast<ETSAVEventPreset>(I % 4);
			Options.Guests = Guests[I];
			if (I==2 || I==5) Options.FOH.SetTableCount(I==2 ? 3 : 2);
			if (I==0 || I==7) Options.Seating={true,4,3,152.4f};
			if (I==1)
			{
				Options.Rig.bPerimeter=true;
				Options.Rig.UplightCount=15;
				if (!FTSAVEventBuilder::Plan(Options,Layout,Message) || Layout.Uplights.Num()!=15 ||
					!FTSAVEventBuilder::MoveUplight(Options,Layout,1,FVector2D(-500.,Layout.RoomWidthCm*.5-57.),false))
					return Failure(TEXT("Quick start uplight placement ")+Message);
			}
			if (I==3 || I==5 || I==6 || I==7)
			{
				Options.FOH.bEnabled=true;
				Options.FOH.bSkirt=I!=7;
				Options.FOH.Height=I==5 ? 100.f : 40.f;
				Options.FOH.Depth=I==7 ? 365.76f : 243.84f;
				Options.FOH.Width=I==5 ? 609.6f : 365.76f;
				Options.FOH.StairPlacement=I==3 ? 1 : I==5 ? 3 : I==6 ? 2 : 4;
				Options.FOH.StairWidth=I==5 ? 121.92f : 91.44f;
				Options.FOH.StairSteps=I==6 ? 2 : 0;
				Options.FOH.bStairRails=I!=7;
				Options.bDrape=true;
				Options.Drape.Color=FColor(65,55,121);
				Options.Drape.bFlown=I==7;
				if (I==3 || I==5) Options.Video.bBlackFlownTruss=true;
				if (I==7) { Options.Drape.Clearance=130;Options.Drape.Width=1100;Options.Drape.HeaderRig.bBlack=false; }
				if (I==6) { Options.Video.bUseFantekTowers=false;Options.Video.bFlown=true;Options.Video.bBlackFlownTruss=true; }
			}
			if (I == 4) Options.bVideo = Options.bAudio = Options.bLighting = false;
			if (I == 2) { Options.RoomWidthCm = 2300; Options.RoomDepthCm = 2950; Options.StageWidthCm = 980; }
			if (I>=5)
			{
				Options.bAdvanced=true;
				Options.bSeatedGuests=true;
				Options.Desk=I==5 ? ETSAVDeskPosition::HouseLeft : ETSAVDeskPosition::HouseRight;
				Options.ExtraRearCm=120;
				Options.DeckHeightCm=80;
				Options.Rig.FrontModel=I==5 ? 1 : I==6 ? 3 : 4;
				Options.Rig.RearModel=I==5 ? 2 : 0;
				Options.Rig.Rear=I==7 ? 0 : 5;
				Options.Rig.StartUniverse=6;
				Options.Rig.StartAddress=495;
				Options.Rig.Look=ETSAVEventLook::CyanPink;
				Options.Video.WidthMm=609.6f;
				Options.Video.HeightMm=304.8f;
				Options.Video.PixelsX=192;
				Options.Video.PixelsY=96;
				Options.Video.Columns=9;
				Options.Video.Rows=7;
				Options.Video.Cameras=I==5 ? 4 : I==6 ? 3 : 1;
				Options.Video.bShowSeams=true;
				Options.Video.PanelWatts=287;
				Options.Video.PanelsPerCircuit=5;
				Options.Video.PanelPowerFactor=.93f;
				Options.Video.CircuitVolts=208;
				Options.Video.bPanelPowerConfirmed=true;
				if (I==5)
				{
					Options.Audio.JointAnglesDeg={.5f,2.f,5.f};
					Options.Audio.PickPoint=10;
					Options.Audio.ToeInDeg=13.5f;
					Options.Audio.bRotateFills=true;
				}
				if (I==7) { Options.Audio.bTwoMotors=true; Options.Audio.ToeInDeg=-8; }
				if (I>=5 && I<=8)
				{
					Options.Rig.bPerimeter=true;
					Options.Rig.UplightModel=(I-5)%FTSAVEventBuilder::UplightModelCount();
					Options.Rig.UplightColor=I==6 ? 3 : 0;
					Options.Rig.UplightCount=I==8 ? 17 : I+6;
					if (I==8)
					{
						Options.Rig.Front=Options.Rig.Rear=0;
						Options.Rig.StartAddress=511;
					}
				}
				if (I==6) { Options.Format=1; Options.Stage.EdgeB=3; Options.Stage.Steps=5; }
				if (I==7) { Options.Format=2; Options.bOutdoor=true; }
				if (I==8)
				{
					Options.Format=1; Options.Video.bUseFantekTowers=false; Options.Video.BottomCm=0;
					if (!FTSAVEventBuilder::Plan(Options,Layout,Message)) return Failure(Message);
					for (int32 J=0; J<6; ++J)
						if (FTSAVEventBuilder::MoveUplight(Options,Layout,0,FVector2D(-450-100*J,Layout.RoomWidthCm*.5-57),false)) break;
					if (Options.Rig.UplightMoves.IsEmpty()) return Failure(TEXT("Manual perimeter fixture placement failed"));
				}
				if (I==9) { Options.bOutdoor=true; Options.bVideo=Options.bLighting=Options.bAudio=false; }
				if (I==6) Options.Video.Placement=ETSAVWallPlacement::HouseRight;
				if (I==7) Options.Video.Placement=ETSAVWallPlacement::HouseLeft;
				if (I==6)
				{
					Options.Audio.bFlown=false;
					Options.Audio.Main=TEXT("la-kara2");
					Options.Audio.Sub=TEXT("la-ks28");
					Options.Audio.Monitor=TEXT("la-x15hiq");
					Options.Audio.Fill=TEXT("la-x8");
					Options.Audio.Rack=TEXT("la-la12x");
					Options.Audio.RackUnits=3;
				}
			}
			if (I==0 || I==5)
			{
				Options.Video.CameraRisers.Add(0, I==0 ? FTSAVEventVideo::DefaultRise : 91.44f);
				if (!FTSAVEventBuilder::Plan(Options,Layout,Message) || Layout.CameraPositions.Num()<2)
					return Failure(TEXT("Camera placement layout failed ")+Message);
				const auto Original=Layout.CameraPositions[0];
				if (FTSAVEventBuilder::MoveCamera(Options,Layout,0,FVector2D::ZeroVector) ||
					FTSAVEventBuilder::MoveCamera(Options,Layout,0,FVector2D(Layout.CameraPositions[1])) ||
					FTSAVEventBuilder::MoveCamera(Options,Layout,0,FVector2D(0,Layout.RoomWidthCm)))
					return Failure(TEXT("Camera allowed on stage, on another tripod or outside the room"));
				const FVector2D Goal(Layout.DeskX+155.,Layout.RoomWidthCm*.5-112.);
				if (!FTSAVEventBuilder::MoveCamera(Options,Layout,0,Goal,&Message) ||
					!FTSAVEventBuilder::Plan(Options,Layout,Message) || !Layout.MovedCameras.Contains(0) ||
					!Layout.CameraPositions[0].Equals(FVector(Goal,Original.Z),.01) ||
					Layout.CameraPositions[1].Z!=FTSAVEventVideo::CameraHeight)
					return Failure(TEXT("Camera map independence or height failed ")+Message);
				if (I==0)
				{
					// Reflow the room after a drag, then build and round-trip the resized layout.
					const float PreviousDepth=Layout.RoomDepthCm;
					Options.ExtraRearCm+=200;
					if (!FTSAVEventBuilder::Plan(Options,Layout,Message) || Layout.RoomDepthCm<=PreviousDepth ||
						!Layout.CameraPositions[0].Equals(FVector(Goal,Original.Z),.01))
						return Failure(TEXT("Resizing the room moved a pinned camera ")+Message);
					FTSAVEventLayout Blocked;
					Options.Video.CameraMoves.Add(0,FVector2D::ZeroVector);
					if (FTSAVEventBuilder::Plan(Options,Blocked,Message) || !Blocked.CameraConflicts.Contains(0) ||
						!Blocked.CameraPositions.IsValidIndex(0) || !FVector2D(Blocked.CameraPositions[0]).IsNearlyZero() ||
						!FTSAVEventBuilder::MoveCamera(Options,Blocked,0,Goal,&Message) ||
						!FTSAVEventBuilder::Plan(Options,Layout,Message) || !Layout.CameraConflicts.IsEmpty())
						return Failure(TEXT("A blocked pin must stay editable until explicitly moved or reset ")+Message);
				}
			}
			const FString Name = FString::Printf(TEXT("%s %d"), Names[I % 4], Options.Guests);
			UE_LOG(LogTSAVPrevisRuntime, Display, TEXT("Testing event %s"), *Name);
			Project->NewProject(Name);
			TSet<FGuid> Reference;
			if (!FTSAVEventBuilder::Build(World, Options, Layout, Message)) return Failure(Message);
			if (I==8 && (!Layout.Uplights[0].bManual || !CheckMovedUplightFeeds(Project->PlanJson,Layout.Uplights[0].Position)))
				return Failure(TEXT("Moved fixture missing DMX or power route"));
			if (I==1 && (!Layout.Uplights[1].bManual || !CheckMovedUplightFeeds(Project->PlanJson,Layout.Uplights[1].Position)))
				return Failure(TEXT("Quick start fixture missing DMX or power route"));
			if (!Project->IsDirty()) return Failure(TEXT("Build was not marked unsaved"));
			if (!Inspect(World, Options, Layout, Reference)) return false;
			if (FTSAVEventBuilder::Build(World, Options, Layout, Message)) return Failure(TEXT("Overlaid a second event"));
			if (!History->Undo() || ObjectCount(World) || History->CanUndo()) return Failure(TEXT("Incomplete undo"));
			if (!History->Redo()) return Failure(TEXT("Cannot redo event"));
			if (!Inspect(World, Options, Layout, Reference)) return false;
			const FString File = FPaths::ConvertRelativePathToFull(Directory / (Name + TEXT(".tsav")));
			if (!Project->SaveProject(File) || Project->IsDirty()) return Failure(TEXT("Cannot save event"));
			if (!Project->LoadProject(File) || Project->IsDirty() || Project->GetProjectName() != Name || History->CanUndo())
				return Failure(TEXT("Cannot restore saved event"));
			if (!Inspect(World, Options, Layout, Reference)) return false;
			if (I==5)
			{
				ATSAVDMXFixture* RearWash=nullptr;
				for (TActorIterator<ATSAVDMXFixture> It(World); It; ++It)
					if (It->HasFixedFloorAim() && It->GetActorForwardVector().X<-.99) { RearWash=*It; break; }
				if (!RearWash) return Failure(TEXT("Expected a fixed rear uplight"));
				const auto Mount=RearWash->GetActorTransform();
				const FVector Target=Mount.GetLocation()+FVector(-30.48,90.,184.);
				const auto* Beam=RearWash->GetBeamLightComponent();
				if (!TSAVLightTools::Aim(RearWash,Target,Message) || !RearWash->GetActorTransform().Equals(Mount) ||
					FVector::DotProduct((Target-Beam->GetComponentLocation()).GetSafeNormal(),Beam->GetForwardVector())<.99999 ||
					!History->Undo() || !Inspect(World,Options,Layout,Reference))
					return Failure(TEXT("Rear uplight 3D aim or undo changed its mounting"));
				TActorIterator<ATSAVVideoSwitcher> Router(World);
				if (!Router) return Failure(TEXT("Missing FOH switcher"));
				ATSAVEventScenery* Desk=nullptr;
				for (TActorIterator<ATSAVEventScenery> It(World); It; ++It)
					if (It->GetSettings().Kind==ETSAVEventPiece::ControlDesk) Desk=*It;
				if (!Desk) return Failure(TEXT("Missing workstation"));
				const auto Before=Desk->CaptureTSAVState();
				const auto Data=Desk->GetSettings();
				auto Riser=Desk->GetFOHSpec();
				// Load an unextended riser from a pre-stair project without adding a new flight.
				auto OldDesk=FJsonObjectConverter::UStructToJsonObject(Data);
				auto OldRiser=FJsonObjectConverter::UStructToJsonObject(Riser);
				OldDesk->SetNumberField(TEXT("width"),320);
				for (const TCHAR* Field : {TEXT("stairPlacement"),TEXT("stairWidth"),TEXT("stairSteps"),TEXT("bStairRails"),TEXT("tableCount"),TEXT("legacyTableWidth")})
					OldRiser->RemoveField(Field);
				OldDesk->SetObjectField(TEXT("riser"),OldRiser);
				FString LegacyJson;
				if (!FJsonSerializer::Serialize(OldDesk.ToSharedRef(),TJsonWriterFactory<>::Create(&LegacyJson)) ||
					!Desk->RestoreTSAVState(LegacyJson) || Desk->GetFOHSpec().StairPlacement!=0 || Desk->GetFOHSpec().TableSpan()!=320.f ||
					!Desk->RestoreTSAVState(Before)) return Failure(TEXT("Legacy FOH stairs compatibility"));
				Riser.SetTableCount(1);
				Riser.bEnabled=false;
				if (!Desk->Configure(Data,Riser) || !History->CommitAppliedActorState(Desk,Before,FText::FromString(TEXT("Test FOH stage"))) ||
					Desk->GetFOHHeightCm()!=0 || Desk->GetFOHSpec().TableCount!=1 || !Desk->GetFOHItems().IsEmpty() ||
					FMath::Abs(Router->GetActorLocation().Z-82.)>.05 || !History->Undo() || Desk->GetFOHSpec().TableCount!=2 ||
					!FMath::IsNearlyEqual(Desk->GetFOHHeightCm(),Options.FOH.Height) || !History->Redo() ||
					Desk->GetFOHSpec().TableCount!=1 || Desk->GetFOHHeightCm()!=0 ||
					!History->Undo() || !Inspect(World,Options,Layout,Reference)) return Failure(TEXT("FOH stage edit history"));
			}
			if (I==6)
			{
				TActorIterator<ATSAVStage> Deck(World);
				if (!Deck) return Failure(TEXT("Stage missing after reload"));
				const auto Before=Deck->CaptureTSAVState();
				auto NewSpec=Deck->GetSpec();
				NewSpec.Height+=30.48f;
				if (!Deck->Configure(NewSpec) || !History->CommitAppliedActorState(*Deck,Before,FText::FromString(TEXT("Raise stage"))))
					return Failure(TEXT("Raise stage"));
				auto CheckPositions=[World](double Height)
				{
					int32 Fills=0, Monitors=0, Band=0, Lectern=0;
					for (TActorIterator<AActor> It(World); It; ++It)
					{
						auto* Identity=It->FindComponentByClass<UTSAVSceneObjectComponent>();
						if (!Identity) continue;
						const FString Title=Identity->DisplayName.ToString();
						const double Z=It->GetActorLocation().Z;
						if (Title.StartsWith(TEXT("Front fill"))) ++Fills;
						else if (Title.StartsWith(TEXT("Wedge "))) ++Monitors;
						else if (Title.StartsWith(TEXT("Drums and"))) ++Band;
						else if (Title.StartsWith(TEXT("Lectern and"))) ++Lectern;
						else
						{
							if (Title.EndsWith(TEXT("tripod")) && FMath::Abs(Z)>.05) return false;
							continue;
						}
						if (FMath::Abs(Z-Height)>.05) return false;
					}
					return Fills==2 && Monitors==2 && Band==1 && Lectern==1;
				};
				if (!CheckPositions(NewSpec.Height) || !History->Undo() || !CheckPositions(Layout.StageHeightCm) ||
					!History->Redo() || !CheckPositions(NewSpec.Height)) return Failure(TEXT("Stage contents, history or unrelated tripod"));
				const FString Raised=FPaths::ConvertRelativePathToFull(Directory / TEXT("Stage contents.tsav"));
				if (!Project->SaveProject(Raised) || !Project->LoadProject(Raised) || !CheckPositions(NewSpec.Height))
					return Failure(TEXT("Deck elevation lost or applied twice on reload"));
				UE_LOG(LogTSAVPrevisRuntime,Display,TEXT("TSAV_STAGE_CONTENTS_PASS fills=2 monitors=2 lectern=1 band=1 save=1 reload=1 jointAngles=1"));
			}
			UE_LOG(LogTSAVPrevisRuntime, Display, TEXT("TSAV_EVENT_CHECK %s objects=%d lights=%d"), *Name, Reference.Num(), Layout.Lights);
		}
		// Include a fixed light, a high-channel assembly, an emissive-only surface
		// and imported procedural housings in actual undo and project round trips.
		for (int32 Trial=0; Trial<2; ++Trial)
		{
			Options={};
			Options.bAdvanced=Options.Rig.bPerimeter=true;
			Options.bVideo=Options.bAudio=false;
			Options.Rig.Front=Options.Rig.Rear=2;
			Options.Rig.UplightCount=6;
			Options.Rig.StartAddress=510;
			const auto& Truss=FTSAVEventBuilder::LightOptions(false);
			const auto& Floor=FTSAVEventBuilder::LightOptions(true);
			Options.Rig.FrontModel=Truss.IndexOfByPredicate([Trial](const auto& Model)
				{ return Trial ? Model->bPixels : Model->bShowPack && Model->Name.Contains(TEXT("PXL Curve 5")); });
			Options.Rig.RearModel=Truss.IndexOfByPredicate([Trial](const auto& Model)
				{ return Trial ? Model->bReview : Model->bShowPack && Model->Name.Contains(TEXT("STAGE PAR COLOUR")); });
			Options.Rig.UplightModel=Floor.IndexOfByPredicate([Trial](const auto& Model)
				{ return Model->bShowPack && Model->Name.Contains(Trial ? TEXT("AECO 15") : TEXT("AX5 TriplePAR")); });
			const FString Name=FString::Printf(TEXT("Catalog %d"),Trial);
			const FString File=FPaths::ConvertRelativePathToFull(Directory / (Name+TEXT(".tsav")));
			Project->NewProject(Name);
			TSet<FGuid> Reference;
			if (!FTSAVEventBuilder::Build(World,Options,Layout,Message)) return Failure(Name+TEXT(" ")+Message);
			if (!Inspect(World,Options,Layout,Reference) || !History->Undo() || ObjectCount(World) || !History->Redo() ||
				!Inspect(World,Options,Layout,Reference) || !Project->SaveProject(File) || !Project->LoadProject(File) ||
				!Inspect(World,Options,Layout,Reference)) return Failure(TEXT("Mixed startup catalog save or history ")+Name);

			TArray<TWeakObjectPtr<AActor>> FloorGroup;
			for (TActorIterator<ATSAVDMXFixture> It(World); It; ++It)
				if (It->IsPerimeterMount()) FloorGroup.Add(*It);
			auto* Panel=CreateWidget<UTSAVLightPanel>(World->GetFirstPlayerController());
			if (!Panel || FloorGroup.Num()!=Options.Rig.UplightCount) return Failure(TEXT("Missing perimeter console group"));
			Panel->SelectConsoleLights(FloorGroup);
			auto* Primary=CastChecked<ATSAVDMXFixture>(FloorGroup[0].Get());
			Panel->ApplyQuickLook(Primary,{{TEXT("Tilt"),.5f}},nullptr);
			// A different fader packet must not overwrite the virtual axes of a PAR.
			Panel->ApplyQuickLook(Primary,{{TEXT("Dimmer"),.63f}},nullptr);
			for (const auto& Member:FloorGroup)
			{
				const auto* Light=CastChecked<ATSAVDMXFixture>(Member.Get());
				if (!Light->GetBeamLightComponent()->GetForwardVector().Equals(FVector::UpVector,.0001) ||
					!FMath::IsNearlyEqual(Light->GetPreviewChannel(TEXT("Tilt")),.5f,.0001f))
					return Failure(TEXT("Common perimeter tilt 50 must be straight up on every wall"));
			}
			Panel->ApplyQuickLook(Primary,{{TEXT("Tilt"),.45f}},nullptr);
			if (!Inspect(World,Options,Layout,Reference)) return Failure(TEXT("Console did not restore common wall angle"));
		}
		UE_LOG(LogTSAVPrevisRuntime,Display,TEXT("TSAV_UPLIGHT_UNIFORM_PASS shared=1 vertical=50 wall=45 fixed=1 mover=1"));
		UE_LOG(LogTSAVPrevisRuntime,Display,TEXT("TSAV_STARTUP_MIXED_PASS fixtures=20 undo=1 redo=1 save=1 reload=1"));
		UE_LOG(LogTSAVPrevisRuntime, Display, TEXT("TSAV_FOH_STAIRS_PASS left=1 right=1 both=1 rear=1 inventory=1 history=1 legacy=1"));
		UE_LOG(LogTSAVPrevisRuntime, Display, TEXT("TSAV_FOH_TABLES_PASS feet=8 floor=3 riser=2 auto-width=1 history=1 legacy=1"));
		UE_LOG(LogTSAVPrevisRuntime, Display, TEXT("TSAV_EVENT_OPTIONS_PASS drape=ground,flown,none FOH=dimensions,inventory,switcher,history LED=towers,flown,ground"));
		UE_LOG(LogTSAVPrevisRuntime, Display, TEXT("TSAV_CAMERA_RISERS_PASS quick=1 advanced=1 independent=1 undo=1 save=1 reload=1"));
		UE_LOG(LogTSAVPrevisRuntime, Display, TEXT("TSAV_UPLIGHTS_PASS plans=5 builds=4 profiles=3 patch=1 undo=1 redo=1 save=1 reload=1"));
		UE_LOG(LogTSAVPrevisRuntime, Display, TEXT("TSAV_UPLIGHT_AIM_PASS rear=1 walls=4 drape=1 lens=1 restored=1 manual=1"));
		UE_LOG(LogTSAVPrevisRuntime, Display, TEXT("TSAV_UPLIGHT_MOVE_PASS snap=1 resize=1 drape=1 blockers=1 reset=1 cables=1 history=1 reload=1"));
		UE_LOG(LogTSAVPrevisRuntime, Display, TEXT("TSAV_ADVANCED_PASS tests=5"));
		if (!ValidateCameraSupports(World,Directory) || !ValidateConfidence(World,Directory) || !ValidateBackdrop(World,Directory)) return false;
		UE_LOG(LogTSAVPrevisRuntime, Display, TEXT("TSAV_EVENTS_PASS presets=4 tests=5 advanced=5"));
		return true;
	}

	static FAutoConsoleCommand ValidateCommand(TEXT("tsav.ValidateEventsAndQuit"),
		TEXT("Validate event layout, video routes, lighting, undo and project round trips in a fresh unattended session."),
		FConsoleCommandDelegate::CreateLambda([]()
		{
			if (GIsEditor || !FApp::IsUnattended()) return;
			FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([](float)
			{
				auto* World = ReadyWorld();
				if (!World) return true;
				Validate(World);
				FPlatformMisc::RequestExit(false);
				return false;
			}), .1f);
		}));

	// Compare the last moving frame against the same shot after the viewer's history settles.
	static void TestVideoMotion(UWorld* World, ATSAVPlayerController* Controller)
	{
		auto Fail=[](){ Failure(TEXT("Invalid video motion test signal or viewer mode")); FPlatformMisc::RequestExit(false); };
		TActorIterator<ATSAVVideoSwitcher> Router(World);
		TActorIterator<ATSAVLEDWall> Wall(World);
		if (!Router || !Wall) return Fail();
		auto* Mesh=Wall->FindComponentByClass<UProceduralMeshComponent>();
		const auto Input=Router->GetBusInputId(TEXT("Preview"));
		Router->Cut();
		if (!Mesh || Router->GetBusInputId(TEXT("Program"))!=Input) return Fail();
		ATSAVCameraActor* Feed=nullptr;
		for (TActorIterator<ATSAVCameraActor> It(World); It; ++It)
			if (It->GetTSAVVideoTexture() && It->GetTSAVVideoTexture()==Wall->GetDisplayedVideoTexture()) Feed=*It;
		auto* Video=Mesh->GetMaterial(0);
		if (!Feed || !Video || !Video->HasPixelAnimation() || !Feed->GetSceneCaptureComponent()->bCaptureEveryFrame
			|| !Router->SetBusInput(TEXT("Program"),Input) || Mesh->GetMaterial(0)!=Video) return Fail();
		const bool bSharp=FParse::Param(FCommandLine::Get(),TEXT("TSAVSharpVideoQA"));
		if (bSharp)
		{
			auto Settings=FTSAVViewerPreferences::Get();
			Settings.bSharpVideo=true;
			Settings.Save();
			Controller->ApplyViewerPreferences(false);
		}
		auto* Viewport=World->GetGameViewport();
		if (!Viewport || Viewport->GetEngineShowFlags()->TemporalAA==bSharp) return Fail();
		const FVector Center=Mesh->Bounds.Origin;
		Controller->ViewFrom(Center-FVector(Mesh->Bounds.BoxExtent.Y*1.45,0,0),Center);
		UE_LOG(LogTSAVPrevisRuntime, Display, TEXT("TSAV_MOTION_START %s sharp=%d"),*Feed->CameraLabel.ToString(),bSharp);
		FTSAVCameraKey Shot;
		Feed->CaptureCameraKey(Shot);
		FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda(
			[Camera=TWeakObjectPtr<ATSAVCameraActor>(Feed),Shot,Frame=0,Start=0.,Fail](float) mutable
		{
			if (!Camera.IsValid()) { Fail(); return false; }
			if (Frame==50) Start=FPlatformTime::Seconds();
			if (Frame<=100)
			{
				auto Move=Shot;
				Move.Pan+=FMath::Min(50,100-Frame)*.06;
				Camera->ApplyCameraKey(Move);
			}
			if (Frame==100 || Frame==140)
			{
				if (Frame==100) UE_LOG(LogTSAVPrevisRuntime, Display, TEXT("TSAV_MOTION_FRAME_MS %.2f"),(FPlatformTime::Seconds()-Start)*1000./50.);
				const auto File=FPaths::ProjectSavedDir()/(Frame==100 ? TEXT("Moving.png") : TEXT("Held.png"));
				FScreenshotRequest::RequestScreenshot(FPaths::ConvertRelativePathToFull(File),false,false);
			}
			if (++Frame<150) return true;
			UE_LOG(LogTSAVPrevisRuntime, Display, TEXT("TSAV_MOTION_PASS"));
			FPlatformMisc::RequestExit(false);
			return false;
		}));
	}

	// A development package can show an unsaved sample for visual inspection without running the test suite.
	static FDelayedAutoRegisterHelper Sample(EDelayedRegisterRunPhase::EndOfEngineInit, []()
	{
		FString Requested;
		if (GIsEditor || !FApp::IsUnattended() || !FParse::Value(FCommandLine::Get(), TEXT("TSAVSample="), Requested)) return;
		FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([Requested](float)
		{
			auto* World = ReadyWorld();
			if (!World) return true;
			FTSAVEventOptions Options;
			FTSAVEventLayout Layout;
			FString Message;
			FParse::Value(FCommandLine::Get(), TEXT("TSAVGuests="), Options.Guests);
			if(FParse::Param(FCommandLine::Get(),TEXT("TSAVHouseOnly")))Options.bLighting=false;
			Options.bAdvanced=FParse::Param(FCommandLine::Get(),TEXT("TSAVAdvanced"));
			if (FParse::Value(FCommandLine::Get(),TEXT("TSAVUplights="),Options.Rig.UplightCount))
			{
				Options.bAdvanced=true;
				Options.Rig.bPerimeter=true;
				FParse::Value(FCommandLine::Get(),TEXT("TSAVUplightColor="),Options.Rig.UplightColor);
				FParse::Value(FCommandLine::Get(),TEXT("TSAVUplightModel="),Options.Rig.UplightModel);
			}
			Options.bOutdoor=FParse::Param(FCommandLine::Get(),TEXT("TSAVOutdoor"));
			Options.FOH.bEnabled=FParse::Param(FCommandLine::Get(),TEXT("TSAVFOHStage"));
			Options.bDrape=FParse::Param(FCommandLine::Get(),TEXT("TSAVDrape"));
			if (Options.bDrape)
			{
				Options.Drape.Color=FColor(45,72,125);
				Options.Drape.Height=488;
				FParse::Value(FCommandLine::Get(),TEXT("TSAVDrapeWidth="),Options.Drape.Width);
				Options.Drape.bFlown=FParse::Param(FCommandLine::Get(),TEXT("TSAVFlownDrape"));
				if(Options.Drape.bFlown) Options.Drape.Clearance=75;
			}
			const bool bCurved=FParse::Param(FCommandLine::Get(),TEXT("TSAVBackdropCurve"));
			Options.bVideo=!FParse::Param(FCommandLine::Get(),TEXT("TSAVBackdropOnly"));
			Options.Backdrop.bEnabled=!Options.bVideo || bCurved || FParse::Param(FCommandLine::Get(),TEXT("TSAVBackdrop"));
			if (bCurved) Options.Backdrop.Bend(-4.f,true);
			if (FParse::Param(FCommandLine::Get(),TEXT("TSAVBackdropFaceted")))
			{
				Options.Backdrop.bEnabled=true;
				Options.Backdrop.Bend(-6.f,false);
			}
			if (FParse::Param(FCommandLine::Get(),TEXT("TSAVBackdropFlown")))
			{
				Options.Backdrop.bEnabled=Options.Backdrop.bFlown=true;
				Options.Backdrop.HeaderRig.Picks=3;
			}
			if (FParse::Param(FCommandLine::Get(),TEXT("TSAVBackdropOpening")))
			{
				auto& B=Options.Backdrop;
				B.bEnabled=true;
				B.PanelEdgeStyles.Init(ETSAVLEDPanelEdgeStyle::Square,B.Columns*B.Rows);
				for (int Row=B.Rows-4;Row<B.Rows;++Row)
					for (int Column:{1,2}) B.PanelEdgeStyles[Row*B.Columns+Column]=ETSAVLEDPanelEdgeStyle::Disabled;
			}
			FParse::Value(FCommandLine::Get(),TEXT("TSAVSideOffset="),Options.Video.SideOffsetCm);
			Options.Video.bProjection=FParse::Param(FCommandLine::Get(),TEXT("TSAVProjectionSides"));
			const bool bVideoMotion=FParse::Param(FCommandLine::Get(),TEXT("TSAVVideoMotionQA"));
			if (bVideoMotion) Options.bPreRunCables=false;
			const bool bConfidenceView=FParse::Param(FCommandLine::Get(),TEXT("TSAVConfidenceView"));
			if (bConfidenceView)
			{
				Options.Video.ConfidenceCount=2;
				Options.Video.ConfidenceOutput[1]=1;
				Options.bPreRunCables=false;
			}
			if(FParse::Param(FCommandLine::Get(),TEXT("TSAVFlownLED")))
			{
				Options.bAdvanced=true;
				Options.Video.bUseFantekTowers=false;
				Options.Video.bFlown=true;
			}
			FParse::Value(FCommandLine::Get(),TEXT("TSAVFormat="),Options.Format);
			if (Options.bAdvanced)
			{
				Options.bSeatedGuests=true;
				Options.Desk=ETSAVDeskPosition::HouseRight;
				Options.Video.PixelsX=Options.Video.PixelsY=160;
				Options.Video.Columns=10;
				Options.Video.Rows=6;
				Options.Audio.Rack=TEXT("meyer-galaxy408");
				Options.Audio.RackUnits=1;
			}
			for (int32 I = 0; I < UE_ARRAY_COUNT(Names); ++I)
			{
				if (!Requested.Equals(Names[I], ESearchCase::IgnoreCase)) continue;
				Options.Preset = static_cast<ETSAVEventPreset>(I);
				if (FParse::Param(FCommandLine::Get(),TEXT("TSAVSeatingQA")))
				{
					Options.Seating.bManual=true;
					Options.RoomWidthCm=2800;
					Options.RoomDepthCm=3400;
				}
				if (!FTSAVEventBuilder::Build(World, Options, Layout, Message)) return Failure(Message);
				World->GetGameInstance()->GetSubsystem<UTSAVProjectSubsystem>()->SetProjectName(Names[I]);
				if(FParse::Param(FCommandLine::Get(),TEXT("TSAVHouseGrid")))
				{
					auto* House=World->GetSubsystem<UTSAVHouseLights>();
					FTSAVHouseSettings Grid;
					Grid.bEnabled=true;
					Grid.bBlackout=FParse::Param(FCommandLine::Get(),TEXT("TSAVHouseBlackout"));
					if(FParse::Param(FCommandLine::Get(),TEXT("TSAVHouseSplit")))
					{
						Grid.Resize(3,2);
						for(int32 Z=0;Z<6;Z+=2)Grid.Zones[Z].Level=0;
					}
					House->SetSettings(Grid);
					UE_LOG(LogTSAVPrevisRuntime,Display,TEXT("TSAV_HOUSE_READY %d x %d"),House->GridSize().X,House->GridSize().Y);
				}
				auto* Controller=CastChecked<ATSAVPlayerController>(World->GetFirstPlayerController());
				int32 Closeup=0;
				if (FParse::Value(FCommandLine::Get(),TEXT("TSAVUplightView="),Closeup) && Layout.Uplights.IsValidIndex(Closeup-1))
				{
					auto* Planner=World->GetGameInstance()->GetSubsystem<UTSAVPlanningSubsystem>();
					if (Planner && Planner->IsCableOverlayVisible()) Planner->ToggleOverlay();
					const auto& P=Layout.Uplights[Closeup-1];
					const FVector Side=FVector::CrossProduct(FVector::UpVector,P.Outward);
					Controller->ViewFrom(P.Position-P.Outward*90.+Side*95.+FVector(0,0,54),P.Position+FVector(0,0,21));
				}
				else if (bConfidenceView)
				{
					const FVector Lip(-Layout.StageDepthCm*.5,0,0);
					Controller->ViewFrom(Lip+FVector(151,69,Layout.StageHeightCm+172),Lip+FVector(-125,0,44));
				}
				else Controller->ViewFrom(Layout.ViewLocation, Layout.ViewTarget);
				UE_LOG(LogTSAVPrevisRuntime, Display, TEXT("TSAV_SAMPLE_READY %s %s"), Names[I], *Message);
				if (bVideoMotion) TestVideoMotion(World,Controller);
				return false;
			}
			return Failure(TEXT("Unknown TSAVSample name"));
		}), .1f);
	});
}
#endif
