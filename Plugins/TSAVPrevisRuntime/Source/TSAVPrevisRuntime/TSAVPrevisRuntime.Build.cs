// Copyright TSAV. All Rights Reserved.

using UnrealBuildTool;

public class TSAVPrevisRuntime : ModuleRules
{
	public TSAVPrevisRuntime(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = ModuleRules.PCHUsageMode.UseExplicitOrSharedPCHs;
		if (Target.Platform == UnrealTargetPlatform.Win64)
			PublicSystemLibraries.AddRange(new[] { "Comdlg32.lib", "Winmm.lib", "mfuuid.lib", "ole32.lib", "Xinput.lib" });
		if (Target.bBuildEditor) PrivateDependencyModuleNames.Add("UnrealEd");

		PublicDependencyModuleNames.AddRange(
			new string[]
			{
				"Core",
				"CoreUObject",
				"CinematicCamera",
				"Engine",
				"EnhancedInput",
				"InputCore",
				"Json",
				"JsonUtilities",
				"Networking",
				"Sockets",
				"Slate",
				"SlateCore",
				"TSAVLEDTools",
				"UMG",
			}
		);

		PrivateDependencyModuleNames.AddRange(
			new string[]
			{
				"WebBrowser",
				"RenderCore",
				"RHI",
				"AssetRegistry",
				"Projects",
				"DMXRuntime",
				"DMXProtocol",
				"DMXGDTF",
				"DMXZip",
				"XmlParser",
				"MediaAssets",
				"ImageCore",
				"MeshDescription",
				"StaticMeshDescription",
				"ProceduralMeshComponent",
			}
		);
	}
}
