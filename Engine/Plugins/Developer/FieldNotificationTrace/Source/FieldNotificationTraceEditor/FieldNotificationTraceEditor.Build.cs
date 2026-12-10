// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using System.IO;
using System.Collections.Generic;
using UnrealBuildTool;

public class FieldNotificationTraceEditor : ModuleRules 
{
	public FieldNotificationTraceEditor(ReadOnlyTargetRules Target) : base(Target)
	{
		PublicDependencyModuleNames.AddRange(
			new string[]
			{
				"Core",
				"CoreUObject",
				"Engine",
				"FieldNotification",
				"FieldNotificationTrace",
			});

		PrivateDependencyModuleNames.AddRange(
			new string[]
			{
				"GameplayInsights",
				"RewindDebuggerInterface",
				"RewindDebuggerRuntimeInterface",
				"Slate",
				"SlateCore",
				"TraceAnalysis",
				"TraceLog",
				"TraceServices",
			});
	}
}
