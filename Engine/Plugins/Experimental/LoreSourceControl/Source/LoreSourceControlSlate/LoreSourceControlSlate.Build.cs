// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;

public class LoreSourceControlSlate : ModuleRules
{
	public LoreSourceControlSlate(ReadOnlyTargetRules Target) : base(Target)
	{
		// !!!
		// Don't add dependencies here that break compatibility with SlateViewer.
		
		PrivateDependencyModuleNames.AddRange(
			new string[] {
				"ApplicationCore",
				"Core",
				"CoreUObject",
				"HTTP",
				"Json",
				"JsonUtilities",
				"InputCore",
				"Projects",
				"Slate",
				"SlateCore",
				"SourceControl",
				"ToolMenus",
				"ToolWidgets",
				"WebBrowser",
			}
		);
		
		if (Target.Type == TargetType.Editor)
		{
			RuntimeDependencies.Add("$(PluginDir)/Content/BranchExplorer/...", StagedFileType.UFS);
		}
		
		CppCompileWarningSettings.UnsafeTypeCastWarningLevel = WarningLevel.Error;
	}
}
