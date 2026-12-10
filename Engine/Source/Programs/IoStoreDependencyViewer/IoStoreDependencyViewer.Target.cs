// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;
using System.Collections.Generic;

[SupportedPlatforms(UnrealPlatformClass.Desktop)]
public class IoStoreDependencyViewerTarget : TargetRules
{
	public IoStoreDependencyViewerTarget(TargetInfo Target) : base(Target)
	{
		Type = TargetType.Program;
		IncludeOrderVersion = EngineIncludeOrderVersion.Latest;
		LinkType = TargetLinkType.Monolithic;
		LaunchModuleName = "IoStoreDependencyViewer";

		// Compile against CoreUObject for IoStore support
		bCompileAgainstEngine = false;
		bCompileAgainstCoreUObject = true;
		bCompileAgainstApplicationCore = true;

		// Console application with GUI
		bIsBuildingConsoleApplication = true;

		// Enable logging
		bUseLoggingInShipping = true;

		// No plugins needed
		bCompileWithPluginSupport = false;
		bIncludePluginsForTargetPlatforms = false;

		// Enable exceptions for IoStoreOnDemandUtilities
		bForceEnableExceptions = true;
	}
}
