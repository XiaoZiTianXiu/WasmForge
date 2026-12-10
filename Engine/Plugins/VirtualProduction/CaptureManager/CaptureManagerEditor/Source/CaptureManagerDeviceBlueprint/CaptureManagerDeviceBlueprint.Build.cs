// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;
using UnrealBuildTool.Rules;

public class CaptureManagerDeviceBlueprint : ModuleRules
{
	public CaptureManagerDeviceBlueprint(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;

		PublicDependencyModuleNames.AddRange(new string[]
		{
			"Core",
			"CoreUObject",
			"Engine",
			"AsyncFunctionResult",
			"CaptureUtilsEditor", // UCaptureCancellableAsyncResult base class and FCaptureProgressNotifier toast
			"ToolsetCore",
		});

		PrivateDependencyModuleNames.AddRange(new string[]
		{
			"CaptureManagerCPSClient",
			"CaptureProtocolStack",
			"CaptureUtils",
			"Networking",
		});

		ShortName = "CapManDevBp";
	}
}
