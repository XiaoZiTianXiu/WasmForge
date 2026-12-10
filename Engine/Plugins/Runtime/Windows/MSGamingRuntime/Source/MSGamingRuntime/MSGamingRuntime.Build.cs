// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;
using EpicGames.Core;

public class MSGamingRuntime : ModuleRules
{
	public MSGamingRuntime(ReadOnlyTargetRules Target) : base(Target)
	{
		PrivateDependencyModuleNames.AddAll( 
			"GRDK",
			"GDKRuntime",
			"GDKSaveGameSystem",            // requires  [PlatformFeatures] SaveGameSystemModule=GDKSaveGameSystem   in your project's WindowsEngine.ini
			"Core"
		);

		if (Target.bCompileAgainstEditor)
		{
			PrivateDependencyModuleNames.Add("UnrealEd");
		}
	}
}
