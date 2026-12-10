// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;

public class TraceInsightsFrontend : ModuleRules
{
	public TraceInsightsFrontend(ReadOnlyTargetRules Target) : base(Target)
	{
		CppCompileWarningSettings.UnsafeTypeCastWarningLevel = WarningLevel.Error;

		PublicDependencyModuleNames.AddRange(
			new string[] {
				"AppFramework", // for RestoreStarshipSuite()
				"ApplicationCore",
				"AutomationDriver",
				"Core",
				"CoreUObject",
				"DesktopPlatform",
				"InputCore",
				"Slate",
				"SlateCore",
				"Sockets",
				"TraceAnalysis",
				"TraceInsightsCore",
				"TraceServices",
				"WorkspaceMenuStructure",
			}
		);

		if (Target.bBuildEditor)
		{
			PrivateDependencyModuleNames.AddRange(
				new string[] {
					"Engine",
				}
			);
		}

		// Modules required for running automation
		if (!Target.bBuildEditor)
		{
			PrivateDependencyModuleNames.AddRange(
				new string[] {
					"AutomationWorker",
					"AutomationController",
					"AutomationWindow",
					"SessionServices",
				}
			);
		}
	}
}
