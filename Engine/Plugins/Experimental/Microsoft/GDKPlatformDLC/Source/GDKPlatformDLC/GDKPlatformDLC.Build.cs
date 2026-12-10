// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;
using EpicGames.Core;

public class GDKPlatformDLC : ModuleRules
{
	public GDKPlatformDLC(ReadOnlyTargetRules Target) : base(Target)
	{
		PrivateDependencyModuleNames.AddAll( 
			"GRDK",
			"GDKRuntime",
            "GDKPackageManifest",	
			"PlatformDLC",
			"Core",
			"CoreUObject",
			"Engine",
			"Projects",
			"AssetRegistry"
		);

		PublicIncludePathModuleNames.Add("GDKRuntime");
	}
}
