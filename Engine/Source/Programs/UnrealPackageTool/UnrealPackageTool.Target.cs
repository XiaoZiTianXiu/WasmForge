// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;

[SupportedPlatforms(UnrealPlatformClass.Desktop)]
public class UnrealPackageToolTarget : TargetRules
{
	public UnrealPackageToolTarget(TargetInfo Target) : base(Target)
	{
		Type = TargetType.Program;
		LinkType = TargetLinkType.Monolithic;
		IncludeOrderVersion = EngineIncludeOrderVersion.Latest;
		LaunchModuleName = "UnrealPackageTool";
		DefaultBuildSettings = BuildSettingsVersion.Latest;

		// Required for CLI11 library 
		bForceEnableRTTI = true;
		bForceEnableExceptions = true;

		bBuildDeveloperTools = false;
		bBuildWithEditorOnlyData = true;

		// Required for asset registry module
		bCompileAgainstApplicationCore = true;
		bCompileAgainstCoreUObject = true;
		bCompileAgainstEngine = false;
		bCompileICU = false;

		bIsBuildingConsoleApplication = true;

		// Stdout is reserved for the structured output (JSON or human-readable text) that the
		// subcommands produce, so the engine must not write to stdout or stderr itself.
		bAllowEngineStdioOutput = false;

		bEnableTrace = true;
	}
}
