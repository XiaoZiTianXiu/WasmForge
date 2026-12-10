// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;

public class MSGameOSSSelector : ModuleRules
{
	public MSGameOSSSelector(ReadOnlyTargetRules Target) : base(Target)
	{
		PrivateDependencyModuleNames.AddRange(new[]{
			"Projects",
			"Core",
			"GRDK",
		});

		//note: this will also require adding to your project's WindowsGame.ini or there'll be a warning during staging
		//[Staging]
		//+AllowedConfigFiles=MyGame/Config/Windows/MSGameOSS/WindowsEngine.ini
		RuntimeDependencies.Add("$(ProjectDir)/Config/Windows/MSGameOSS/*.ini", StagedFileType.UFS);
	}
}
