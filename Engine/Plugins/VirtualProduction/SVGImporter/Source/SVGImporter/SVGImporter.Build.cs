// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;

public class SVGImporter : ModuleRules
{
	public SVGImporter(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = ModuleRules.PCHUsageMode.UseExplicitOrSharedPCHs;

		PublicDependencyModuleNames.AddRange(
			new string[]
			{
				"Core",
				"GeometryFramework",
			});

		PrivateDependencyModuleNames.AddRange(
			new string[]
			{
				"Core",
				"CoreUObject",
				"DeveloperSettings",
				"Engine",
				"GeometryAlgorithms",
				"GeometryCore",
				"GeometryFramework",
				"GeometryScriptingCore",
				"Projects",
				"RHI",
				"Slate",
				"SlateCore",
			});

		// todo: there are some things we can move to editor module (e.g. SVGHelperLibrary)
		if (Target.Type == TargetRules.TargetType.Editor)
		{
			PublicDependencyModuleNames.AddRange(
				new string[]
				{
					"GeometryScriptingEditor",
					"LevelEditor",
					"UnrealEd"
				});
		}

		AddEngineThirdPartyPrivateStaticDependencies(Target, "Nanosvg");
	}
}
