// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;

public class TurnkeyIO : ModuleRules
{
	public TurnkeyIO(ReadOnlyTargetRules Target) : base(Target)
	{
		PrivateDependencyModuleNames.AddRange(
			new string[] {
				"Core",
			}
		);

		if (Target.bBuildDeveloperTools)
		{
			PrivateDependencyModuleNames.AddRange(
				new string[] {
				"CoreUObject",
				"Sockets",
				"Slate",
				"SlateCore",
				"Json",
				"ToolWidgets",
				}
			);

			PublicDefinitions.Add("WITH_TURNKEY_EDITOR_IO_SERVER=1");
		}
		else
		{
			PublicDefinitions.Add("WITH_TURNKEY_EDITOR_IO_SERVER=0");
		}
	}
}
