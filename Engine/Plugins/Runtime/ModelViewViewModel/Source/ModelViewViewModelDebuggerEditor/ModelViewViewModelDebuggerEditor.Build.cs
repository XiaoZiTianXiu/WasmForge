// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using System.IO;
using System.Collections.Generic;
using UnrealBuildTool;

public class ModelViewViewModelDebuggerEditor : ModuleRules 
{
	public ModelViewViewModelDebuggerEditor(ReadOnlyTargetRules Target) : base(Target)
	{
		ShortName = "MVVMDebuggerEditor";

		PublicDependencyModuleNames.AddRange(
			new string[]
			{
				"Core",
				"CoreUObject",
				"ModelViewViewModel",
				"ModelViewViewModelDebugger",
			});

		PrivateDependencyModuleNames.AddRange(
			new string[]
			{
				"InputCore",
				"LevelEditor",
				"MessageLog",
				"Projects",
				"SlateCore",
				"Slate",
				"ToolMenus",
				"ToolWidgets",
				"WorkspaceMenuStructure",
			});
	}
}
