// Copyright TSAV. All Rights Reserved.
#include "TSAVEventEdit.h"
#include "TSAVCameraRiser.h"
#include "Scene/TSAVBackdropWall.h"
#include "Audio/TSAVAudio.h"
#include "Cable/TSAVCableSubsystem.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Interaction/TSAVSceneObjectComponent.h"
#include "JsonObjectConverter.h"
#include "Dom/JsonObject.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Library/DMXEntityFixturePatch.h"
#include "Project/TSAVProjectSubsystem.h"
#include "Scene/TSAVSceneGenerator.h"
#include "TSAVDMXFixture.h"
#include "TSAVVideoSwitcher.h"
#include "Video/TSAVCameraActor.h"
#include "Video/TSAVConfidenceMonitor.h"

namespace TSAVEdit
{
	using E=ETSAVEventPiece;
	using Builder=FTSAVEventBuilder;
	static UTSAVSceneObjectComponent* Tag(AActor* Actor)
	{
		return Actor->FindComponentByClass<UTSAVSceneObjectComponent>();
	}

	// Only used on freshly generated actors, and as a one-time migration of old stock labels.
	// Subsequent edits look up the original ID, so renaming or duplicating a light is safe.
	static FString Role(AActor* Actor,int32& Section)
	{
		const auto* Info=Tag(Actor);
		const FString Name=Info->DisplayName.ToString();
		if (auto* Piece=Cast<ATSAVEventScenery>(Actor))
		{
			switch (Piece->GetSettings().Kind)
			{
			case E::Room: case E::Outdoor: return TEXT("venue");
			case E::ControlDesk: return TEXT("desk");
			case E::CameraStand: case E::CameraPole: case E::OperatorDeck: case E::CameraRiser:
			{
				if (!Name.StartsWith(TEXT("CAM "))) return {};
				const auto Kind=Piece->GetSettings().Kind;
				return FString::Printf(TEXT("%s%d"),Kind==E::CameraRiser ? TEXT("riser") : Kind==E::OperatorDeck ? TEXT("operator") :
					TEXT("stand"),FCString::Atoi(*Name+4)-1);
			}
			case E::Band: case E::Lectern: case E::SoundStack: return Name;
			case E::Seats: case E::Rounds: case E::Audience: case E::Classroom: case E::Chevron: case E::Cabaret: case E::Communal:
				return FString::Printf(TEXT("section%d"),Section++);
			default: return {};
			}
		}
		if (Actor->IsA<ATSAVModel>()) return Info->ObjectType==ETSAVObjectType::Venue ? TEXT("venue") : TEXT("stage");
		if (Actor->IsA<ATSAVStage>() && Name==TEXT("Main stage")) return TEXT("stage");
		if (Actor->IsA<ATSAVDrape>() && Name.StartsWith(TEXT("Upstage | "))) return TEXT("drape");
		if (Actor->IsA<ATSAVSceneGenerator>() && Name==TEXT("Pit barrier")) return Name;
		if (Actor->IsA<ATSAVBackdropWall>() && Name==TEXT("Stage LED backdrop")) return TEXT("backdrop");
		if (Actor->IsA<ATSAVVideoSwitcher>() && Name==TEXT("Video switcher")) return TEXT("switcher");
		if (Actor->IsA<ATSAVLEDWall>() || Actor->IsA<ATSAVProjection>())
		{
			if (Name==TEXT("Left LED wall") || Name==TEXT("Left projection screen")) return TEXT("left");
			if (Name==TEXT("Right LED wall") || Name==TEXT("Right projection screen")) return TEXT("right");
		}
		if (Actor->IsA<ATSAVConfidenceMonitor>() && Name.StartsWith(TEXT("Confidence "))) return Name;
		if (Actor->IsA<ATSAVCameraActor>() && Name.StartsWith(TEXT("CAM ")) && Name.Contains(TEXT(" | ")))
			return FString::Printf(TEXT("camera%d"),FCString::Atoi(*Name+4)-1);
		FString Position, Model;
		if (!Name.Split(TEXT(" | "),&Position,&Model)) return {};
		if (Actor->IsA<ATSAVAudioActor>() && (Position.StartsWith(TEXT("Wedge ")) || Position.StartsWith(TEXT("Front fill ")) ||
			Position==TEXT("Left main") || Position==TEXT("Left subs") || Position==TEXT("Right main") ||
			Position==TEXT("Right subs") || Position==TEXT("Stage rack"))) return Position;
		if (Actor->IsA<ATSAVF34Rig>() && (Position==TEXT("Front truss") || Position==TEXT("Upstage truss"))) return Position;
		if (Actor->IsA<ATSAVDMXFixture>() && (Position.StartsWith(TEXT("Front ")) || Position.StartsWith(TEXT("Back ")) ||
			Position.StartsWith(TEXT("Uplight ")))) return Position;
		return {};
	}

	static FTSAVEventMember Member(AActor* Actor)
	{
		FTSAVEventMember Entry;
		Entry.Id=Tag(Actor)->ObjectId;
		Entry.Name=Tag(Actor)->DisplayName.ToString();
		Entry.Location=Actor->GetActorLocation();
		Entry.Rotation=Actor->GetActorRotation();
		if (auto* Light=Cast<ATSAVDMXFixture>(Actor))
			if (auto* Patch=Light->GetFixturePatch())
			{
				Entry.Universe=Patch->GetUniverseID();
				Entry.Address=Patch->GetStartingChannel();
			}
		return Entry;
	}

	static void ModelIds(FTSAVEventRecipe& Setup,bool bRead)
	{
		auto& R=Setup.Options.Rig;
		int32* Indices[]={&R.FrontModel,&R.RearModel,&R.UplightModel};
		for (int32 I=0;I<3;++I)
		{
			const auto& Catalog=Builder::LightOptions(I==2);
			int32& Index=*Indices[I];
			if (!bRead) Setup.LightModels.Add(Catalog.IsValidIndex(Index) ? Catalog[Index]->Id : NAME_None);
			else if (Setup.LightModels.IsValidIndex(I) && !Setup.LightModels[I].IsNone())
				Index=Catalog.IndexOfByPredicate([&](const auto& Item){return Item->Id==Setup.LightModels[I];});
		}
	}
}

bool FTSAVEventEdit::DecodeRecipe(const FString& Source, FTSAVEventRecipe& Result)
{
	// The converter supplies defaults for missing fields. A present recipe
	// must contain actual event options, even for a room with no members.
	TSharedPtr<FJsonObject> Body;
	if (!FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Source),Body) || !Body ||
		(!Body->HasTypedField<EJson::Object>(TEXT("options")) && !Body->HasTypedField<EJson::Object>(TEXT("Options"))) ||
		!FJsonObjectConverter::JsonObjectToUStruct(Body.ToSharedRef(),&Result,0,0) || Result.Version!=1)
		return false;
	TSet<FGuid> Used;
	for (const auto& Entry : Result.Members)
	{
		if (!Entry.Value.Id.IsValid() || Used.Contains(Entry.Value.Id)) return false;
		Used.Add(Entry.Value.Id);
	}
	return true;
}

bool FTSAVEventEdit::Read(UWorld* World)
{
	using namespace TSAVEdit;
	auto* Game=World ? World->GetGameInstance() : nullptr;
	auto* Doc=Game ? Game->GetSubsystem<UTSAVProjectSubsystem>() : nullptr;
	if (!Doc) return false;
	TMap<FGuid,AActor*> Objects;
	bool bHasDesk=false;
	for (TActorIterator<AActor> It(World);It;++It)
	{
		if (auto* Info=Tag(*It))
		{
			Objects.Add(Info->ObjectId,*It);
			if (auto* Piece=Cast<ATSAVEventScenery>(*It)) bHasDesk|=Piece->GetSettings().Kind==E::ControlDesk;
		}
	}
	if (Doc->EventSetup.IsEmpty())
	{
		if (Objects.IsEmpty()) return false;
		bInferred=true;
		// A hand-built scene has no builder provenance. Keep all its objects and add the new layout.
		if (!bHasDesk) return true;
		int32 Section=0;
		for (auto& Item:Objects)
		{
			auto* Actor=Item.Value;
			if (Tag(Actor)->DisplayName.ToString().EndsWith(TEXT(" Copy"),ESearchCase::IgnoreCase)) continue;
			const auto Key=Role(Actor,Section);
			if (Key.IsEmpty() || Live.Contains(Key)) continue;
			Live.Add(Key,Actor);
			Previous.Members.Add(Key,Member(Actor));
		}
		Infer();
		auto* Cable=Game->GetSubsystem<UTSAVCableSubsystem>();
		Previous.Options.bPreRunCables=Cable && Cable->HasRuns();
	}
	else
	{
		if (!DecodeRecipe(Doc->EventSetup,Previous)) return false;
		for (const auto& Entry:Previous.Members)
		{
			if (auto* Actor=Objects.FindRef(Entry.Value.Id)) Live.Add(Entry.Key,Actor);
		}
		ModelIds(Previous,true);
	}
	ReadLiveSettings();
	return true;
}

void FTSAVSideMap::Read(const FTSAVBackdropSpec& Spec)
{
	bMapped=Spec.bUseCanvasMapping;
	Grid=FIntPoint(Spec.Columns,Spec.Rows);
	Canvas=Spec.CanvasResolution;
	Position=Spec.CanvasPosition;
	Pixels=Spec.CabinetPixelOffsets;
	Links=Spec.CabinetDataLinks;
	PanelPixels=FIntPoint(Spec.PanelResolutionX,Spec.PanelResolutionY);
	Edges=Spec.PanelEdgeStyles;
	Pattern=Spec.LinkPattern;
}

FTSAVBackdropSpec FTSAVEventVideo::SideDraft(bool bLeft,bool bAdvanced) const
{
	const auto& Patch=bLeft ? LeftMap : RightMap;
	FIntPoint Grid=bAdvanced ? FIntPoint(Columns,Rows) : FIntPoint(16,9);
	FIntPoint Pixels=bAdvanced ? FIntPoint(PixelsX,PixelsY) : FIntPoint(80,80);
	// A wall may have been resized separately in its full LED editor. Until a
	// shared field changes, map and stage each screen at its own dimensions.
	if (Grid==LoadedGrid && Pixels==LoadedPixels && Patch.Grid.X>0 && Patch.Grid.X<=64 &&
		Patch.Grid.Y>0 && Patch.Grid.Y<=64 && Patch.PanelPixels.X>0 && Patch.PanelPixels.Y>0)
	{
		Grid=Patch.Grid;
		Pixels=Patch.PanelPixels;
	}
	auto Spec=Patch.Draft(Grid.X,Grid.Y,Pixels.X,Pixels.Y);
	if (!bAdvanced && Patch.Grid==FIntPoint::ZeroValue) Spec.CanvasResolution=Spec.Resolution();
	return Spec;
}

FTSAVBackdropSpec FTSAVSideMap::Draft(int32 Columns,int32 Rows,int32 Width,int32 Height) const
{
	FTSAVBackdropSpec Spec;
	Spec.bAudienceOrder=false;
	Spec.PanelResolutionX=Width;
	Spec.PanelResolutionY=Height;
	Spec.bUseCanvasMapping=bMapped;
	Spec.CanvasResolution=Canvas;
	Spec.CanvasPosition=Position;
	Spec.Columns=Columns;
	Spec.Rows=Rows;
	if (Grid.X>0 && Grid.X<=64 && Grid.Y>0 && Grid.Y<=64)
	{
		Spec.Columns=Grid.X;
		Spec.Rows=Grid.Y;
		if (Edges.Num()==Grid.X*Grid.Y) Spec.PanelEdgeStyles=Edges;
		Spec.LinkPattern=Pattern;
		if (Pixels.Num()==Grid.X*Grid.Y) Spec.CabinetPixelOffsets=Pixels;
		if (Links.Num()==Grid.X*Grid.Y) Spec.CabinetDataLinks=Links;
		Spec.Resize(Columns,Rows);
	}
	if (!bMapped && Spec.CabinetPixelOffsets.IsEmpty() && Position==FIntPoint::ZeroValue) Spec.CanvasResolution=Spec.Resolution();
	else if (Spec.CabinetPixelOffsets.IsEmpty() && Position==FIntPoint::ZeroValue && Grid==FIntPoint::ZeroValue)
		Spec.CanvasResolution=FIntPoint(FMath::Max(Canvas.X,Columns*Width), FMath::Max(Canvas.Y,Rows*Height));
	return Spec;
}

bool FTSAVEventBuilder::Read(UWorld* World,FTSAVEventOptions& Options,bool& bInferred)
{
	FTSAVEventEdit Edit;
	if (!Edit.Read(World)) return false;
	bInferred=Edit.bInferred;
	Options=MoveTemp(Edit.Previous.Options);
	return true;
}

void FTSAVEventEdit::Infer()
{
	using namespace TSAVEdit;
	auto& O=Previous.Options;
	auto& Audio=O.Audio;
	auto& R=O.Rig;
	auto& V=O.Video;
	O.bDrape=Live.Contains(TEXT("drape"));
	O.bVideo=Live.Contains(TEXT("left")) || Live.Contains(TEXT("right"));
	O.Backdrop.bEnabled=Live.Contains(TEXT("backdrop"));
	O.bAudio=Live.Contains(TEXT("Left PA and sub"));
	O.bAdvanced=false;
	V.Placement=Live.Contains(TEXT("left")) ? Live.Contains(TEXT("right")) ? ETSAVWallPlacement::Both :
		ETSAVWallPlacement::HouseLeft : ETSAVWallPlacement::HouseRight;
	O.bLighting=false;
	Audio.Fills=Audio.Monitors=Audio.SubsPerSide=0;
	R.Front=R.Rear=R.UplightCount=0;
	int32 Guests=0,Cameras=0;
	int32 Start=MAX_int32;
	for (const auto& Pair:Live)
	{
		const auto& Key=Pair.Key;
		auto* Actor=Pair.Value;
		const auto& Entry=Previous.Members.FindChecked(Key);
		const FVector At=Entry.Location;
		if (auto* Piece=Cast<ATSAVEventScenery>(Actor))
		{
			const auto& S=Piece->GetSettings();
			if (Key.StartsWith(TEXT("section")))
			{
				Guests+=S.Count;
				O.bSeatedGuests=S.Height>1 && S.Kind!=E::Audience;
				for (int P=0;P<4;++P) for (int I=0;I<Builder::FormatCount;++I)
					if (Entry.Name.StartsWith(FString(Builder::FormatName(ETSAVEventPreset(P),I))+TEXT(" | ")))
					{ O.Preset=ETSAVEventPreset(P); O.Format=I; }
			}
			if (Key==TEXT("venue"))
			{
				O.bOutdoor=S.Kind==E::Outdoor;
				O.RoomWidthCm=S.Width;
				O.RoomDepthCm=S.Depth;
			}
			if (Key==TEXT("desk")) O.Desk=At.Y < -1 ? ETSAVDeskPosition::HouseLeft : At.Y > 1 ? ETSAVDeskPosition::HouseRight : ETSAVDeskPosition::Center;
			if (Key.StartsWith(TEXT("stand")))
			{
				const int32 I=FCString::Atoi(*Key+5);
				if (I<0 || I>=FTSAVEventVideo::MaxFeeds) continue;
				Cameras=FMath::Max(Cameras,I+1);
				if (S.Kind==E::CameraPole) V.PTZHeads.Add(I,S.Count);
			}
		}
		if (auto* Light=Cast<ATSAVDMXFixture>(Actor))
		{
			O.bLighting=true;
			const bool bFloor=Key.StartsWith(TEXT("Uplight "));
			const auto& Models=Builder::LightOptions(bFloor);
			int32 Model=Models.IndexOfByPredicate([Light](const auto& M){return M->Id==Light->FixtureDefinitionId;});
			Model=FMath::Max(Model,0);
			if (bFloor) { R.bPerimeter=true; ++R.UplightCount; R.UplightModel=Model; }
			else if (Key.StartsWith(TEXT("Front "))) { ++R.Front; R.FrontModel=Model; }
			else { ++R.Rear; R.RearModel=Model; }
			const int32 Patch=Entry.Universe*512+Entry.Address;
			if (Patch>0 && Patch<Start) { R.StartUniverse=Entry.Universe; R.StartAddress=Entry.Address; Start=Patch; }
		}
		if (auto* Speaker=Cast<ATSAVAudioActor>(Actor); Speaker && Speaker->GetModel())
		{
			O.bAdvanced=O.bAudio=true;
			const FString Id=Speaker->GetModel()->Id;
			if (Key.EndsWith(TEXT(" main")))
			{
				Audio.Main=Id; Audio.MainPerSide=Speaker->GetCount();
				Audio.bFlown=Speaker->IsFlown(); Audio.bTwoMotors=Speaker->GetMotorCount()==2;
				Audio.PickPoint=Speaker->GetPickPoint(); Audio.SplayDeg=FMath::RoundToInt(Speaker->GetSplayDeg());
				Audio.JointAnglesDeg=Speaker->GetJointAnglesDeg(); Audio.TiltDeg=FMath::RoundToInt(Speaker->GetTiltDeg());
				Audio.ToeInDeg=Entry.Rotation.Yaw*(At.Y<0 ? -1 : 1);
				if (Audio.bFlown) Audio.TopCm=At.Z;
			}
			if (Key.EndsWith(TEXT(" subs"))) { Audio.Sub=Id; Audio.SubsPerSide=Speaker->GetCount(); }
			if (Key.StartsWith(TEXT("Wedge "))) { Audio.Monitor=Id; ++Audio.Monitors; }
			if (Key.StartsWith(TEXT("Front fill "))) {Audio.Fill=Id; ++Audio.Fills; Audio.bRotateFills=Speaker->IsSideways();}
			if (Key==TEXT("Stage rack")) { Audio.Rack=Id; Audio.RackUnits=Speaker->GetCount(); }
		}
		if (auto* Rig=Cast<ATSAVF34Rig>(Actor)) { O.Truss=Rig->GetSettings(); R.TrimCm=At.Z; }
		if (auto* Projector=Cast<ATSAVProjection>(Actor))
		{
			V.bProjection=true; V.Projection=Projector->GetSpec();
			V.ProjectionBottomCm=At.Z-V.Projection.Height*.5f;
		}
		if (auto* Monitor=Cast<ATSAVConfidenceMonitor>(Actor))
		{
			const int I=Key==TEXT("Confidence 2") ? 1 : 0;
			V.ConfidenceCount=FMath::Max(V.ConfidenceCount,I+1);
			V.ConfidenceInches=Monitor->GetDiagonalInches();
			const FName Bus=Monitor->VideoBusName;
			V.ConfidenceOutput[I]=Bus==TEXT("Preview") ? 1 : Bus==TEXT("Aux 1") ? 2 : Bus==TEXT("Aux 2") ? 3 : 0;
		}
	}
	if (Guests>0) O.Guests=Guests;
	if (Cameras>0) V.Cameras=Cameras;
	O.bAdvanced|=R.FrontModel || R.RearModel || R.Front!=R.Rear || R.Front>12 || (O.bLighting && R.Front<4);
}

void FTSAVEventEdit::ReadLiveSettings()
{
	using namespace TSAVEdit;
	auto& O=Previous.Options;
	if (auto* Venue=Cast<ATSAVModel>(Live.FindRef(TEXT("venue")))) O.RoomImport=Venue->GetSpec();
	if (auto* Stage=Cast<ATSAVModel>(Live.FindRef(TEXT("stage")))) O.StageImport=Stage->GetSpec();
	if (auto* Desk=Cast<ATSAVEventScenery>(Live.FindRef(TEXT("desk")))) O.FOH=Desk->GetFOHSpec();

	FTSAVEventLayout L;
	FString Reason;
	Builder::Plan(O,L,Reason);
	if (auto* Stage=Cast<ATSAVStage>(Live.FindRef(TEXT("stage"))))
	{
		O.Stage=Stage->GetSpec();
		if (bInferred || !FMath::IsNearlyEqual(L.StageWidthCm,O.Stage.Width,.01f)) O.StageWidthCm=O.Stage.Width;
		if (bInferred || !FMath::IsNearlyEqual(L.StageDepthCm,O.Stage.Depth,.01f)) O.StageDepthCm=O.Stage.Depth;
		if (bInferred || !FMath::IsNearlyEqual(L.StageHeightCm,O.Stage.Height,.01f)) O.DeckHeightCm=O.Stage.Height;
	}
	if (auto* Drape=Cast<ATSAVDrape>(Live.FindRef(TEXT("drape"))))
	{
		const bool bAuto=O.Drape.Width==0 && FMath::IsNearlyEqual(L.DrapeWidth,Drape->GetSpec().Width,.01f);
		O.Drape=Drape->GetSpec();
		if (bAuto) O.Drape.Width=0;
	}
	if (auto* Wall=Cast<ATSAVBackdropWall>(Live.FindRef(TEXT("backdrop"))))
	{
		O.Backdrop.ReadFrom(*Wall);
		if (Wall->bUseVideoSwitcher) O.Backdrop.Output=Wall->VideoBusName;
		if (bInferred) O.Backdrop.BottomCm=FMath::Max(0.f,float(Wall->GetActorLocation().Z)-O.DeckHeightCm-Wall->PanelHeightCm*Wall->Rows*.5f);
	}
	auto& V=O.Video;
	for (const auto* Key:{TEXT("left"),TEXT("right")})
		if (auto* Surface=Cast<ATSAVLEDWall>(Live.FindRef(Key)))
		{
			FTSAVBackdropSpec Spec;
			Spec.ReadFrom(*Surface);
			(FCString::Strcmp(Key,TEXT("left"))==0?V.LeftMap:V.RightMap).Read(Spec);
		}
	auto* Side=Live.FindRef(TEXT("left"));
	if (!Side) Side=Live.FindRef(TEXT("right"));
	if (auto* Wall=Cast<ATSAVLEDWall>(Side))
	{
		auto Pixels=Wall->GetEffectivePanelResolution();
		if (bInferred) O.bAdvanced|=Wall->Columns!=16 || Wall->Rows!=9 || Pixels!=FIntPoint(80,80);
		if (O.bAdvanced)
		{
			V.Columns=Wall->Columns; V.Rows=Wall->Rows;
			V.PixelsX=Pixels.X; V.PixelsY=Pixels.Y;
			V.WidthMm=Wall->PanelWidthCm*10; V.HeightMm=Wall->PanelHeightCm*10;
			V.bShowSeams=Wall->bShowPanelSeams; V.bUseFantekTowers=Wall->bUseFantekTowers;
			V.bFlown=Wall->bFlown; V.bBlackFlownTruss=Wall->bBlackFlownTruss;
			V.PanelWatts=Wall->PanelWatts; V.PanelPowerFactor=Wall->PanelPowerFactor; V.CircuitVolts=Wall->CircuitVolts;
			V.PanelsPerCircuit=Wall->PanelsPerCircuit; V.bPanelPowerConfirmed=Wall->bPanelPowerConfirmed;
			if (bInferred) V.BottomCm=FMath::Max(0.f,float(Wall->GetActorLocation().Z)-Wall->PanelHeightCm*Wall->Rows*.5f);
		}
	}
	V.LoadedGrid=O.bAdvanced ? FIntPoint(V.Columns,V.Rows) : FIntPoint(16,9);
	V.LoadedPixels=O.bAdvanced ? FIntPoint(V.PixelsX,V.PixelsY) : FIntPoint(80,80);
	for (int32 I=0;I<FMath::Clamp(V.Cameras,0,FTSAVEventVideo::MaxFeeds);++I)
	{
		const FString Base=FString::Printf(TEXT("stand%d"),I);
		if (auto* Stand=Live.FindRef(Base))
		{
			const auto XY=FVector2D(Stand->GetActorLocation());
			if (!XY.Equals(FVector2D(Previous.Members.FindChecked(Base).Location),.05)) V.CameraMoves.Add(I,XY);
		}
		if (auto* Riser=Cast<ATSAVEventScenery>(Live.FindRef(FString::Printf(TEXT("riser%d"),I))))
		{
			const auto Station=FTSAVCameraRiser::Find(Riser);
			V.CameraRisers.Add(I,Riser->GetSettings().Height);
			if (Station.Deck)
			{
				V.OperatorStairs.Add(I,Station.StairSide());
				const auto Deck=FString::Printf(TEXT("operator%d"),I);
				if (!Live.Contains(Deck)) {Live.Add(Deck,Station.Deck); Previous.Members.Add(Deck,Member(Station.Deck));}
			}
			else V.OperatorStairs.Remove(I);
		}
	}
	if (!Builder::Plan(O,L,Reason)) return;
	for (int32 I=0;I<L.CameraPositions.Num();++I)
	{
		auto* Stand=Live.FindRef(FString::Printf(TEXT("stand%d"),I));
		if (bInferred && Stand && FVector::Dist2D(Stand->GetActorLocation(),L.CameraPositions[I])>.1)
			Builder::MoveCamera(O,L,I,FVector2D(Stand->GetActorLocation()));
	}
	for (int32 I=0;I<L.ConfidencePositions.Num();++I)
	{
		const auto Key=FString::Printf(TEXT("Confidence %d"),I+1);
		if (auto* Monitor=Live.FindRef(Key); Monitor && FVector::Dist2D(Monitor->GetActorLocation(),L.ConfidencePositions[I])>.1)
			Builder::MoveConfidence(O,L,I,FVector2D(Monitor->GetActorLocation()));
	}
}

namespace TSAVEdit
{
	// Comparing only the relevant builder fields preserves asymmetric side walls and
	// individually routed screens when the operator changes another department.
	static bool UnchangedSurface(const FString& Key,const FTSAVEventOptions& Old,const FTSAVEventOptions& Next)
	{
		const auto& A=Old.Video;
		const auto& B=Next.Video;
		if (Key==TEXT("backdrop"))
			return FTSAVBackdropSpec::StaticStruct()->CompareScriptStruct(&Old.Backdrop,&Next.Backdrop,0);
		if (Key.StartsWith(TEXT("Confidence ")))
		{
			const int I=Key==TEXT("Confidence 2") ? 1 : 0;
			return A.ConfidenceInches==B.ConfidenceInches && A.ConfidenceOutput[I]==B.ConfidenceOutput[I];
		}
		if (A.bProjection!=B.bProjection) return false;
		if (A.bProjection) return FTSAVProjectionSpec::StaticStruct()->CompareScriptStruct(&A.Projection,&B.Projection,0);
		if (Old.bAdvanced!=Next.bAdvanced) return false;
		if (!Next.bAdvanced)
			return Old.RoomWidthCm==Next.RoomWidthCm && Old.StageWidthCm==Next.StageWidthCm &&
				Old.Guests==Next.Guests && A.SideOffsetCm==B.SideOffsetCm;
		return A.Columns==B.Columns && A.Rows==B.Rows && A.WidthMm==B.WidthMm && A.HeightMm==B.HeightMm &&
			A.PixelsX==B.PixelsX && A.PixelsY==B.PixelsY && A.bShowSeams==B.bShowSeams &&
			A.PanelWatts==B.PanelWatts && A.PanelPowerFactor==B.PanelPowerFactor && A.CircuitVolts==B.CircuitVolts &&
			A.PanelsPerCircuit==B.PanelsPerCircuit && A.bPanelPowerConfirmed==B.bPanelPowerConfirmed &&
			A.bUseFantekTowers==B.bUseFantekTowers && A.bFlown==B.bFlown && A.bBlackFlownTruss==B.bBlackFlownTruss;
	}

	static bool MergeLight(ATSAVDMXFixture* Light,ATSAVDMXFixture* Original,const FTSAVEventOptions& Was,
		const FTSAVEventOptions& Now,const FTSAVEventMember& Old,const FTSAVEventMember& Generated,bool bFloor)
	{
		if (Original->FixtureDefinitionId!=Light->FixtureDefinitionId) return true;
		const float Level=Light->PreviewDimmer;
		const auto Color=Light->PreviewColor;
		if (!Light->RestoreTSAVState(Original->CaptureTSAVState()) || !Light->GetFixturePatch()) return false;
		const auto* Prior=Light->GetFixturePatch();
		const bool bAutomatic=(Old.Universe==Prior->GetUniverseID() && Old.Address==Prior->GetStartingChannel());
		const bool bRepatch=Was.Rig.StartUniverse!=Now.Rig.StartUniverse || Was.Rig.StartAddress!=Now.Rig.StartAddress;
		if ((bRepatch || (bAutomatic && (Old.Universe!=Generated.Universe || Old.Address!=Generated.Address))) &&
			!Light->SetIndividualPatchAddress(Generated.Universe,Generated.Address)) return false;
		const bool bColor=Was.Preset!=Now.Preset || Was.Rig.Look!=Now.Rig.Look || (bFloor && Was.Rig.UplightColor!=Now.Rig.UplightColor);
		const bool bLevel=Was.Rig.LevelPercent!=Now.Rig.LevelPercent;
		if (bColor || bLevel)
		{
			FDMXNormalizedAttributeValueMap Values;
			if (bLevel)
			{
				Light->PreviewDimmer=Level;
				Values.Map.Add(Light->DimmerAttribute,Level);
			}
			if (bColor)
			{
				Light->PreviewColor=Color;
				Values.Map.Add(Light->RedAttribute,Color.R);
				Values.Map.Add(Light->GreenAttribute,Color.G);
				Values.Map.Add(Light->BlueAttribute,Color.B);
			}
			Light->ApplyAttributeValues(Values,true);
		}
		return true;
	}

	// A project can include additional patches, independent of the initial rig.
	// Reserve them first, then fit the updated rig without touching manually added actors.
	static bool FitPatches(const TArray<AActor*>& Staged,const TMap<FString,AActor*>& Live)
	{
		TSet<AActor*> Ignore(Staged);
		for (const auto& Item:Live) Ignore.Add(Item.Value);
		TSet<int32> Used;
		if (auto* Venue=FTSAVVenuePatch::For(Staged[0]->GetWorld())) for (const auto& B:Venue->Blocks)
			for (int32 N=B.Y;N<=B.Z;++N) Used.Add((B.X-1)*512+N-1);
		auto Reserve=[&](ATSAVDMXFixture* Light,bool bFixed)
		{
			const auto* Patch=Light->GetFixturePatch();
			if (!Patch) return bFixed;
			const int32 Count=Patch->GetChannelSpan();
			int32 Start=(Patch->GetUniverseID()-1)*512+Patch->GetStartingChannel()-1;
			if (Count<1 || Count>512 || Start<0 || Start>=63999*512) return bFixed;
			const int32 Initial=Start;
			if (!bFixed)
			{
				for (int32 I=0;I<Count;++I)
				{
					if (Start%512+Count>512) { Start+=512-Start%512; I=0; }
					if (Used.Contains(Start+I)) { Start+=I+1; I=-1; }
				}
				if (Start>=63999*512 || (Start!=Initial && !Light->SetIndividualPatchAddress(Start/512+1,Start%512+1))) return false;
			}
			for (int32 I=0;I<Count;++I) Used.Add(Start+I);
			return true;
		};
		for (TActorIterator<ATSAVDMXFixture> It(Staged[0]->GetWorld()); It; ++It)
			if (!Ignore.Contains(*It)) Reserve(*It,true);
		for (auto* Actor:Staged)
			if (auto* Light=Cast<ATSAVDMXFixture>(Actor); Light && !Reserve(Light,false)) return false;
		return true;
	}
}

bool FTSAVEventEdit::Prepare(const FTSAVEventOptions& Options,const TArray<AActor*>& Staged,FString& Setup,FString& Error)
{
	using namespace TSAVEdit;
	FTSAVEventRecipe Next;
	Next.Options=Options;
	ModelIds(Next,false);
	int32 Section=0;
	TMap<FGuid,FGuid> Rebind;
	ATSAVVideoSwitcher* Router=nullptr;
	TSet<AActor*> RetainRoute;
	Error=TEXT("The revised layout could not be linked. Your current show is unchanged.");
	for (auto* Actor:Staged)
	{
		const FString Key=Role(Actor,Section);
		if (Key.IsEmpty() || Next.Members.Contains(Key)) return false;
		auto& Generated=Next.Members.Add(Key,Member(Actor));
		if (auto* Switcher=Cast<ATSAVVideoSwitcher>(Actor)) Router=Switcher;
		auto* Original=Live.FindRef(Key);
		if (!Original) continue;
		const auto& Old=Previous.Members.FindChecked(Key);
		auto* Info=Tag(Actor);
		Rebind.Add(Info->ObjectId,Old.Id);
		Generated.Id=Info->ObjectId=Old.Id;
		auto* Source=Tag(Original);
		if (Source->DisplayName.ToString()!=Old.Name) Info->DisplayName=Source->DisplayName;
		Info->bLocked=Source->bLocked;
		Info->SetObjectVisible(Source->bVisible);
		if (Actor->GetClass()!=Original->GetClass()) continue;
		// A manually moved component stays put until its generated placement changes.
		const auto Pose=Original->GetActorTransform();
		if (Generated.Location.Equals(Old.Location,.01)) Actor->SetActorLocation(Pose.GetLocation());
		if (Generated.Rotation.Equals(Old.Rotation,.01) || !Original->GetActorRotation().Equals(Old.Rotation,.01))
			Actor->SetActorRotation(Pose.GetRotation());
		Actor->SetActorScale3D(Pose.GetScale3D());
		if (auto* Screen=Cast<ATSAVMediaSurfaceActor>(Actor); Screen && UnchangedSurface(Key,Previous.Options,Options))
		{
			if (!Screen->RestoreTSAVState(CastChecked<ATSAVMediaSurfaceActor>(Original)->CaptureTSAVState())) return false;
			// A patch edit does not replace custom curves, openings, display
			// settings or the input route of the original side wall.
			if (auto* Wall=Cast<ATSAVLEDWall>(Screen); Wall && (Key==TEXT("left") || Key==TEXT("right")))
			{
				const bool bLeft=Key==TEXT("left");
				const auto& Prior=bLeft ? Previous.Options.Video.LeftMap : Previous.Options.Video.RightMap;
				const auto& Patch=bLeft ? Options.Video.LeftMap : Options.Video.RightMap;
				if (!FTSAVSideMap::StaticStruct()->CompareScriptStruct(&Prior,&Patch,0))
				{
					const auto Pixels=Wall->GetEffectivePanelResolution();
					const auto Map=Patch.Draft(Wall->Columns,Wall->Rows,Pixels.X,Pixels.Y);
					Wall->bUseCanvasMapping=Map.bUseCanvasMapping;
					Wall->CanvasResolution=Map.CanvasResolution;
					Wall->CanvasPosition=Map.CanvasPosition;
					Wall->CabinetPixelOffsets=Map.CabinetPixelOffsets;
					Wall->CabinetDataLinks=Map.CabinetDataLinks;
					Wall->RebuildPanelLayout();
					if (!Wall->IsCanvasMappingValid()) return false;
				}
			}
			RetainRoute.Add(Actor);
		}
		if (auto* Speaker=Cast<ATSAVAudioActor>(Actor); Speaker &&
			FTSAVEventAudio::StaticStruct()->CompareScriptStruct(&Previous.Options.Audio,&Options.Audio,0))
			if (!Speaker->RestoreTSAVState(CastChecked<ATSAVAudioActor>(Original)->CaptureTSAVState())) return false;
		if (auto* Light=Cast<ATSAVDMXFixture>(Actor))
		{
			if (!MergeLight(Light,CastChecked<ATSAVDMXFixture>(Original),Previous.Options,Options,Old,Generated,Key.StartsWith(TEXT("Uplight "))))
				return false;
		}
		if (auto* Camera=Cast<ATSAVCameraActor>(Actor))
		{
			const auto* Prior=CastChecked<ATSAVCameraActor>(Original);
			Camera->CameraId=Prior->CameraId;
			if (Camera->IsPTZ()==Prior->IsPTZ() && !Camera->RestoreTSAVState(Prior->CaptureTSAVState())) return false;
		}
	}
	if (!Previous.Members.IsEmpty() || bInferred)
	{
		if (!FitPatches(Staged,Live)) { Error=TEXT("Unable to fit the revised lighting patch. Check available universes."); return false; }
		if (Router)
		{
			if (auto* Prior=Cast<ATSAVVideoSwitcher>(Live.FindRef(TEXT("switcher"))))
				if (!Router->RestoreTSAVState(Prior->CaptureTSAVState())) return false;
			Router->DiscoverSources();
			if (Options.Backdrop.bEnabled)
			{
				const FName Bus=Options.Backdrop.Output;
				const auto Still=Router->EnsureBackdropInput();
				if (!Router->GetBusInputId(Bus).IsValid()) Router->SetBusInput(Bus,Still);
			}
		}
		for (auto* Actor:Staged)
		{
			if (auto* Riser=Cast<ATSAVEventScenery>(Actor); Riser && Riser->GetSettings().Kind==E::CameraRiser)
			{
				auto S=Riser->GetSettings();
				for (auto& Id:S.CameraParts) if (const auto* Replaced=Rebind.Find(Id)) Id=*Replaced;
				if (!Riser->Configure(S)) return false;
			}
			if (auto* Screen=Cast<ATSAVMediaSurfaceActor>(Actor); Screen && Router && !RetainRoute.Contains(Actor))
			{
				const auto Bus=Screen->VideoBusName;
				if (!Router->GetBusInputId(Bus).IsValid()) Router->SetBusInput(Bus,Router->GetBusInputId(TEXT("Program")));
				Screen->SetVideoRoute(Router,Bus);
			}
		}
	}
	if (!FJsonObjectConverter::UStructToJsonObjectString(Next,Setup,0,0,0,nullptr,false)) return false;
	Error.Reset();
	return true;
}
