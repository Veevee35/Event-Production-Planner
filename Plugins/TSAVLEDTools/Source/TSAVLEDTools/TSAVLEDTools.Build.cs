// Copyright TSAV. All Rights Reserved.

using UnrealBuildTool;

public class TSAVLEDTools : ModuleRules
{
	public TSAVLEDTools(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = ModuleRules.PCHUsageMode.UseExplicitOrSharedPCHs;

		PublicDependencyModuleNames.AddRange(
			new string[]
			{
				"Core",
				"CoreUObject",
				"AssetRegistry",
				"DMXProtocol",
				"DMXRuntime",
				"Engine",
				"MediaAssets",
				"Json",
				"JsonUtilities",
				"ProceduralMeshComponent",
			}
		);

		PrivateDependencyModuleNames.Add("MediaIOCore");
		PrivateDependencyModuleNames.Add("NDIMedia");
		PrivateDependencyModuleNames.Add("ImageWriteQueue");
		PrivateDependencyModuleNames.Add("ImageWrapper");
		RuntimeDependencies.Add("$(PluginDir)/Content/FixtureLayouts/Emitters.json", StagedFileType.UFS);
	}
}
