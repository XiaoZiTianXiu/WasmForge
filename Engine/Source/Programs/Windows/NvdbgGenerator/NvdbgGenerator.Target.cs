// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;

[SupportedPlatforms("Win64")]
public class NvdbgGeneratorTarget : TargetRules
{
	public NvdbgGeneratorTarget(TargetInfo Target) : base(Target)
	{
		Type                                = TargetType.Program;
		LinkType                            = TargetLinkType.Modular;
		IncludeOrderVersion                 = EngineIncludeOrderVersion.Latest;
		LaunchModuleName                    = "NvdbgGenerator";

		bUseXGEController                   = false;
		bCompileFreeType                    = false;
		bLoggingToMemoryEnabled             = false;
		bUseLoggingInShipping               = true;
		bCompileWithAccessibilitySupport    = false;
		bCompileWithPluginSupport           = true;
		bIncludePluginsForTargetPlatforms   = true;
		bWithServerCode                     = false;
		bCompileNavmeshClusterLinks         = false;
		bCompileNavmeshSegmentLinks         = false;
		bCompileRecast                      = false;
		bCompileICU                         = false;
		bWithLiveCoding                     = false;
		bBuildDeveloperTools                = false;
		bBuildWithEditorOnlyData            = true;
		bCompileAgainstEngine               = false;
		bCompileAgainstCoreUObject          = true;
		bCompileAgainstApplicationCore      = true;
		bUsesSlate                          = false;
		bIsBuildingConsoleApplication       = true;
		bForceBuildTargetPlatforms          = true;
		bAreTargetSDKVersionsRelevantOverride = false;

		WindowsPlatform.bUseBundledDbgHelp = false;
		WindowsPlatform.bPixProfilingEnabled = false;
		WindowsPlatform.bMergeIdenticalCOMDATs = true;
		WindowsPlatform.bStripUnreferencedSymbols = true;

		bEnableTrace = false;
	}
}
