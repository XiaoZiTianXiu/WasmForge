// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;
using EpicGames.Core;

public class GDKVirtualKeyboard : ModuleRules
{
	public GDKVirtualKeyboard(ReadOnlyTargetRules Target) : base(Target)
	{
		PrivateDependencyModuleNames.AddAll( 
			"SlateCore",
			"Slate",
			"GDKRuntime",
			"GRDK"
		);

		PublicDependencyModuleNames.AddAll(
			"Core"
		);
	}
}
