// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;
using System.IO;
using UnrealBuildTool.Rules;

public class CaptureManagerIngestBlueprint : ModuleRules
{
	public CaptureManagerIngestBlueprint(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;

		PublicDependencyModuleNames.AddRange(new string[]
		{
			"Core",
			"CoreUObject",
			"Engine",
			"CaptureDataCore",
			"AsyncFunctionResult", // UCaptureManagerIngestAsyncResult (Internal header)
			"CaptureUtilsEditor",  // UCaptureCancellableAsyncResult base class and FCaptureProgressNotifier toast
			"ToolsetCore",         // IToolsetProvider on UCaptureManagerIngestBlueprintLibrary (Internal header)
		});

		PrivateDependencyModuleNames.AddRange(new string[]
		{
			"CaptureMetadataExtraction",
			"CaptureDataConverter",
			"CaptureManagerTakeMetadata",
			"DataIngestCore",
			"DataIngestCoreEditor",
			"CaptureUtils",
			"CaptureManagerEditorSettings",
			"NamingTokens"
		});

		ShortName = "CapManIngBp";
	}
}
