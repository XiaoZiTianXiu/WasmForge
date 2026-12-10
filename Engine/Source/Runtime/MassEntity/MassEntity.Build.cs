// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;

public class MassEntity : ModuleRules
{
	public MassEntity(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = ModuleRules.PCHUsageMode.UseExplicitOrSharedPCHs;

		CppCompileWarningSettings.UnsafeTypeCastWarningLevel = WarningLevel.Warning;

		PublicDependencyModuleNames.AddRange(
			new string[] {
				"Core",
				"CoreUObject",
				"Engine",
				"DeveloperSettings",
				"MassCore",
				"TraceLog",
			}
		);

		PrivateDependencyModuleNames.AddRange(
			new string[] {
				"RewindDebuggerRuntimeInterface",
			}
		);

		if (Target.bBuildEditor || Target.bCompileAgainstEditor)
		{
			PrivateDependencyModuleNames.Add("UnrealEd");
			PrivateDependencyModuleNames.Add("EditorSubsystem");
		}

		// UE 5.9: bExcludeEngineTestModules (default false) keeps the automation-test suite (and the AITestSuite it pulls in,
		// 2.5 MB of a Development wasm) out of a game; the trim profiles set it
		if (Target.bBuildDeveloperTools && !Target.bExcludeEngineTestModules)
		{
			DynamicallyLoadedModuleNames.Add("MassEntityTestSuite");
		}
	}
}
