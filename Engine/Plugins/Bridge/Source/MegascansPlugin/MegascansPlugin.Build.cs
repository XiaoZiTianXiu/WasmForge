// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
namespace UnrealBuildTool.Rules
{
	public class MegascansPlugin : ModuleRules
	{
		public MegascansPlugin(ReadOnlyTargetRules Target)
			: base(Target)
		{
			PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;


			PrivateDependencyModuleNames.AddRange(
				new string[]
				{
					"AssetRegistry",
					"ContentBrowser",
					"Core",
					"CoreUObject",
					"EditorStyle",
					"Engine",
					"LevelEditor",
					"Settings",
					"Slate",
					"SlateCore",
					"Sockets",
					"Networking",
					"Json",
					"JsonUtilities",
					"MaterialEditor",
					"UnrealEd",
					"FoliageEdit",
					"Foliage",
					"HTTP",
					"StaticMeshEditor",
					"MeshBuilder",
					"TargetPlatform",
					"EditorScriptingUtilities",
					"Projects",
					"ApplicationCore",
					"MetaHumanSDKEditor"
				}
			);
		}
	}
}