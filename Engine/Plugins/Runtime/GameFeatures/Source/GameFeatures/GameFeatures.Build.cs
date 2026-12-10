// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

namespace UnrealBuildTool.Rules
{
	public class GameFeatures : ModuleRules
	{
		public GameFeatures(ReadOnlyTargetRules Target) : base(Target)
		{
			bTreatAsEngineModule = true;

			PublicDependencyModuleNames.AddRange(
				new string[]
				{
					"Core",
					"CoreUObject",
					"DeveloperSettings",
					"Engine",
					"ModularGameplay",
					"DataRegistry"
				}
			);

			PrivateDependencyModuleNames.AddRange(
				new string[]
				{
					"AssetRegistry",
					"GameplayTags",
					"InstallBundleManager",
					"IoStoreOnDemandCore",
					"IrisCore",
					"Json",
					"JsonUtilities",
					"PakFile",
					"Projects",
					"RenderCore", // required for FDeferredCleanupInterface
					"TraceLog",
				}
			);

			PublicIncludePathModuleNames.AddRange(
				new string[]
				{
					"IoStoreOnDemandCore",
				}
			);

			if (Target.bBuildEditor)
			{
				PrivateDependencyModuleNames.AddRange(
					new string[]
					{
						"UnrealEd",
						"PlacementMode",
						"PluginUtils",
					}
				);
			}
		}
	}
}
