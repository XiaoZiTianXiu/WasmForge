// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;

public class IoStoreDependencyViewer : ModuleRules
{
	public IoStoreDependencyViewer(ReadOnlyTargetRules Target) : base(Target)
	{
		PublicIncludePaths.Add("Runtime/Launch/Public");
		PrivateIncludePaths.Add("Runtime/Launch/Private");

		// Add internal include paths for IoStore
		PrivateIncludePaths.Add("Runtime/Core/Internal");
		PrivateIncludePaths.Add("Runtime/Experimental/IoStore/OnDemandCore/Internal");

		// Enable exceptions for IoStoreOnDemandUtilities
		bEnableExceptions = true;

		PrivateDependencyModuleNames.AddRange(new string[] {
			"ApplicationCore",
			"BuildSettings",
			"Core",
			"CoreUObject",
			"DesktopPlatform",
			"HTTP",
			"InputCore",
			"IoStoreOnDemand",
			"IoStoreOnDemandCore",
			"IoStoreOnDemandUtilities",
			"Json",
			"JsonUtilities",
			"PakFile",
			"Projects",
			"RSA",
			"Slate",
			"SlateCore",
			"StandaloneRenderer",
		});
	}
}
