// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;

public class TedsRevisionControl : ModuleRules
{
	public TedsRevisionControl(ReadOnlyTargetRules Target) : base(Target)
	{
		// Enable truncation warnings in this module
		CppCompileWarningSettings.UnsafeTypeCastWarningLevel = WarningLevel.Warning;

		PCHUsage = ModuleRules.PCHUsageMode.UseExplicitOrSharedPCHs;

		if (Target.bBuildEditor)
		{
			PublicIncludePaths.AddRange(new string[] {});
			PrivateIncludePaths.AddRange(new string[] {});

			PublicDependencyModuleNames.AddRange(
				new string[]
				{
					"Core",
					"CoreUObject",
					"Engine",
					"SourceControl",
					"TypedElementFramework",
				});

			PrivateDependencyModuleNames.AddRange(new string[]
			{
				"TedsActorCompatibility",
				"TedsEditorCompatibility",
				"SourceControlViewport",
			});

			DynamicallyLoadedModuleNames.AddRange(new string[] {});
		}
	}
}