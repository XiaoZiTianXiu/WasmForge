// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

namespace UnrealBuildTool.Rules
{
	public class RewindDebugger : ModuleRules
	{
		public RewindDebugger(ReadOnlyTargetRules Target) : base(Target)
		{
			PrivateDependencyModuleNames.AddRange(
			new string[]
			{
				"ActorPickerMode",
				"Core",
				"CoreUObject",
				"DeveloperSettings",
				"Engine",
				"GameplayInsights",
				"InputCore",
				"LevelSequence", // required for hard coded level sequence special case in ObjectTrack
				"MassCore", // required for the default FMassEntityHandle selector struct type
				"RewindDebuggerInterface",
				"RewindDebuggerRuntime",
				"Slate",
				"SlateCore",
				"Sockets",
				"StatusBar",
				"ToolMenus",
				"ToolWidgets",
				"TraceAnalysis",
				"TraceBasedDebuggers",
				"TraceBasedDebuggersAnalysis",
				"TraceInsights",
				"TraceLog",
				"TraceServices",
				"UnrealEd",
				"WorkspaceMenuStructure",
			});
		}
	}
}

