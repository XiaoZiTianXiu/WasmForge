// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;

public class BootstrapPackagedGame : ModuleRules
{
	public BootstrapPackagedGame(ReadOnlyTargetRules Target) : base(Target)
	{
		bTreatAsEngineModule = true; // For internal headers

		PrivateIncludePathModuleNames.Add("ApplicationCore");

		PublicSystemLibraries.Add("shlwapi.lib");
		PublicSystemLibraries.Add("version.lib");
	}
}
