// Copyright TSAV. All Rights Reserved.

#include "TSAVDMXFixtureCatalog.h"
#include "TSAVShowFixtures.h"
#include "Library/DMXEntityFixturePatch.h"
#include "Library/DMXEntityFixtureType.h"
#include "Library/DMXLibrary.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(TSAVDMXFixtureCatalog)

const FSoftObjectPath UTSAVDMXFixtureCatalog::DefaultCatalogPath(
	TEXT("/Game/TSAV/Fixtures/DMX/DA_TSAVFixtureCatalog.DA_TSAVFixtureCatalog"));

bool FTSAVDMXFixtureDefinition::IsLightOption() const
{
	// Older catalogs contain non-light DMX devices, some with a generated moving-head body.
	// Match audited profile IDs. Words like "test" or "power" also occur in valid light names.
	static const TSet<FName> NonLights = {
		// Truss, hangers, mounts and electrical accessories.
		FName(TEXT("Global_Truss_Global_Truss_F34_Rev1")),
		FName(TEXT("set_U_Frame_50_V1_1")),
		FName(TEXT("Martin_Professional_MAC_One_Fourbar_20260525")),
		FName(TEXT("Martin_Professional_MAC_One_VDO_Grid_Mount_Ring_20260525")),
		FName(TEXT("Martin_Professional_VDO_Dual_Header_20260525")),
		FName(TEXT("Martin_Professional_VDO_Single_Adapter_20260525")),
		FName(TEXT("Martin_Professional_DCE_DataSplitterBooster_IP_20260607")),
		FName(TEXT("Martin_Professional_DCE_PSU_240_IP_20260609")),
		FName(TEXT("Martin_Professional_Exterior_AC_Feeder_20260602")),
		FName(TEXT("Martin_Professional_Exterior_DC_Feeder_20260602")),
		FName(TEXT("Martin_Professional_P3_PowerPort_2000_20260607")),
		FName(TEXT("Martin_Professional_P3_PowerPort_500_IP_Install_20260607")),
		FName(TEXT("Martin_Professional_P3_PowerPort_500_IP_Rental_20260607")),
		FName(TEXT("PRstage_Dimmer_Pack_4_Ver_1_02")),
		// Controllers, test profiles and non-emitting devices.
		FName(TEXT("Martin_Professional_Macula_Base_Station_20260810")),
		FName(TEXT("Martin_Professional_P3_Global_20210406")),
		FName(TEXT("Martin_Professional_P3_Motion_20210406")),
		FName(TEXT("Madmapper_MadMapper_Controller_MateoVH_1")),
		FName(TEXT("Pangolin_Laser_Systems_FB4_Version_1_1")),
		FName(TEXT("Trolley_Trolley_testmode000")),
		FName(TEXT("User_Test_22_0201")),
		// Atmospheric effects, launchers and spark machines use different controls.
		FName(TEXT("American_DJ_Fog_Fury_Jett_Ver1")),
		FName(TEXT("Avilexx_Sparkus_2_Working_File")),
		FName(TEXT("Cameo_Steam_Wizard_2000_1_2_1_Out_for_real_World_testing_updated_Color_Wheel")),
		FName(TEXT("CLF_Lighting_CO2_Blaster_Yet_2026_04_03")),
		FName(TEXT("CONFETTI_AND_STREAMER_STADIUMSHOT_III_V_1Dec2024")),
		FName(TEXT("Lightmaxx_Cannon_Shot_FX_Four_1_4_Out_for_real_world_testing_updated_Channel_Sets")),
		FName(TEXT("MagicFX_SPARXTAR_Release_1_0")),
		FName(TEXT("Pro_light_London_HAZE_1500_Pro_Last_rev")),
		FName(TEXT("PRstage_FOG_1500_Ver_1_2")),
		FName(TEXT("PRstage_Haze_Tour_1500_Oil_Ver_1_1")),
		FName(TEXT("PRstage_LOWFOG_3000_Ver_1_3")),
		FName(TEXT("SHOWVEN_CREEPER_AQ_PLUS_V1_4")),
		FName(TEXT("SHOWVEN_Showven_Sparkular_V1_0")),
		FName(TEXT("Smoke_Factory_Tour_Hazer_II_Release_1_0"))
	};
	return !DefinitionId.IsNone() && ShowKind!=TEXT("Other") && !NonLights.Contains(DefinitionId);
}

void UTSAVDMXFixtureCatalog::PostLoad()
{
	Super::PostLoad();
	if (GIsEditor || IsRunningCommandlet() || !IsInGameThread() || GetPathName() != DefaultCatalogPath.ToString()) return;

	// The legacy catalog packed some sparse modes by adding the widths of
	// their individual functions. A control on channel 57 still needs all
	// 57 addresses, even if the source describes only 13 bytes of functions.
	// Preserve all valid assignments. Move only undersized templates to
	// unused universes, with the same fixture and patch IDs, in game memory.
	int32 NextUniverse = 1;
	int32 NextAddress = 1;
	for (const auto& Def : Fixtures) NextUniverse = FMath::Max(NextUniverse, Def.Universe + 1);
	for (auto& Def : Fixtures)
	{
		auto* Library = Def.DMXLibrary.LoadSynchronous();
		auto* Patch = Library ? Cast<UDMXEntityFixturePatch>(Library->FindEntity(Def.FixturePatchId)) : nullptr;
		auto* Type = Patch ? Patch->GetFixtureType() : nullptr;
		if (!Type || !Type->Modes.IsValidIndex(Patch->GetActiveModeIndex())) continue;
		auto& Mode = Type->Modes[Patch->GetActiveModeIndex()];
		int32 Span = Mode.ChannelSpan;
		for (const auto& Function : Mode.Functions) Span = FMath::Max(Span, Function.GetLastChannel());
		if (Span <= Def.ChannelSpan || Span > 512) continue;
		if (NextAddress + Span - 1 > 512)
		{
			++NextUniverse;
			NextAddress = 1;
		}
		if (NextUniverse > 63999) break;
		Mode.bAutoChannelSpan = false;
		Mode.ChannelSpan = Span;
		Patch->SetUniverseID(NextUniverse);
		Patch->SetStartingChannel(NextAddress);
		Patch->RebuildCache();
		Def.Universe = NextUniverse;
		Def.Address = NextAddress;
		Def.ChannelSpan = Span;
		NextAddress += Span;
	}
	TSAVShowFixtures::Load(*this, NextUniverse+1);
}

const FTSAVDMXFixtureDefinition* UTSAVDMXFixtureCatalog::FindFixture(const FName DefinitionId) const
{
	return Fixtures.FindByPredicate([DefinitionId](const FTSAVDMXFixtureDefinition& Fixture)
	{
		return Fixture.DefinitionId == DefinitionId;
	});
}
