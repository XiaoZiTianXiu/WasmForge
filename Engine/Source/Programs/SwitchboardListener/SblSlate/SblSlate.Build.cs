// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;


public class SblSlate : ModuleRules
{
	public SblSlate(ReadOnlyTargetRules Target) : base(Target)
	{
		PublicDefinitions.Add("SBL_SLATE=1");

		PublicDependencyModuleNames.AddRange(
			new string[]
			{
				"SblCore",
				"SlateCore",
			}
		);

		PrivateDependencyModuleNames.AddRange(
			new string[]
			{
				"OutputLog",
				"Slate",
				"SlateReflector",
				"StandaloneRenderer",
				"ToolMenus",
			}
		);
	}
}
