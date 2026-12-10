// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;
using System.IO;

public class DisplayClusterStageMonitoring : ModuleRules
{
	public DisplayClusterStageMonitoring(ReadOnlyTargetRules Target) : base(Target)
	{
		PrivateDependencyModuleNames.AddRange(
			new string[] {
				"Core",
				"CoreUObject",
				"DeveloperSettings",
				"DisplayCluster",
				"DisplayClusterConfiguration",
				"Engine",
				"RenderCore",
				"RHI",
				"StageDataCore",
			});

		PrivateIncludePathModuleNames.AddRange([
			"D3D11RHI",
			"D3D12RHI",
		]);

		AddEngineThirdPartyPrivateStaticDependencies(Target, "NVAPI");
	}
}
