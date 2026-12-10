// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;

public class SourceControl : ModuleRules
{
	public SourceControl(ReadOnlyTargetRules Target) : base(Target)
	{
		// Script-facing function descriptions are the tool schema, so keep them in Shipping editors.
		bForcePreserveMetaDataInShippingEditor = true;

		PublicDependencyModuleNames.AddRange(
			new string[] {
				"AsyncFunctionResult",
				"Core",
				"CoreUObject",
				"DeveloperSettings",
				"ToolsetCore",
			}
		);

		if (Target.bUsesSlate)
		{
			PublicDefinitions.Add("SOURCE_CONTROL_WITH_SLATE=1");
			PublicDependencyModuleNames.AddRange(
				new string[] {
					"SlateCore",
				}
			);

			PrivateDependencyModuleNames.AddRange(
				new string[] {
					"Slate",
					"RenderCore",
					"RHI"
				}
			);
		}
		else
		{
			PublicDefinitions.Add("SOURCE_CONTROL_WITH_SLATE=0");
		}

		PrivateDependencyModuleNames.AddRange(
			new string[] {
				"AssetRegistry"
			}
		);

		if (Target.bBuildEditor)
		{
			PrivateDependencyModuleNames.AddRange(
				new string[] {
					"EditorFramework",
					"Engine",
					"UnrealEd",
				}
			);

			DynamicallyLoadedModuleNames.AddRange(
				new string[] {
					"AssetTools"
				}
			);

			CircularlyReferencedDependentModules.Add("UnrealEd");
		}

		if (Target.bBuildDeveloperTools)
		{
			PrivateDependencyModuleNames.AddRange(
				new string[] {
					"MessageLog",
				}
			);
		}

		if (Target.Configuration != UnrealTargetConfiguration.Shipping)
		{
			PrecompileForTargets = PrecompileTargetsType.Any;
		}

		CppCompileWarningSettings.UnsafeTypeCastWarningLevel = WarningLevel.Error;
	}
}
