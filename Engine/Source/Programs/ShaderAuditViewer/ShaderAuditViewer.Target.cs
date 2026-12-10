// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;

[SupportedPlatforms(UnrealPlatformClass.Desktop)]
public class ShaderAuditViewerTarget : TargetRules
{
	public ShaderAuditViewerTarget(TargetInfo Target) : base(Target)
	{
		Type = TargetType.Program;
		LinkType = TargetLinkType.Modular;
		LaunchModuleName = "ShaderAuditViewer";	
		IncludeOrderVersion = EngineIncludeOrderVersion.Latest;
		DefaultBuildSettings = BuildSettingsVersion.Latest;

		// Use Unique build environment so plugin module DLLs land next to the executable
		// rather than in the plugin's own Binaries dir. The Windows loader can't resolve
		// statically-imported plugin DLLs from <plugin>/Binaries/Win64 at exe startup
		// (the plugin manager only runs post-main()).
		BuildEnvironment = TargetBuildEnvironment.Unique;

		// Standalone Slate application — no engine, no editor
		bCompileAgainstEngine = false;
		bCompileAgainstCoreUObject = true;
		bBuildDeveloperTools = true;
		bBuildWithEditorOnlyData = true;
		bCompileICU = false;
		bIsBuildingConsoleApplication = true;
		bHasExports = false;
	}
}
