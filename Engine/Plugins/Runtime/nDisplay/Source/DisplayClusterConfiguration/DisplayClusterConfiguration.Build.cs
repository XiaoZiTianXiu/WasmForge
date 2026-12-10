// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;
using System.IO;

public class DisplayClusterConfiguration : ModuleRules
{
	public DisplayClusterConfiguration(ReadOnlyTargetRules ROTargetRules) : base(ROTargetRules)
	{
		PublicIncludePathModuleNames.AddRange(
			new string[] {
				"DisplayCluster",
				"DisplayClusterProjection",
				"DisplayClusterShaders",
			});

		PublicDependencyModuleNames.AddRange(
			new string[] {
				"ActorLayerUtilities",
				"CinematicCamera",
				"MediaAssets",
				"MediaIOCore",
				"OpenColorIO",
				"TimeManagement",
			});

		PrivateDependencyModuleNames.AddRange(
			new string[] {
				"Core",
				"CoreUObject",
				"Engine",
				"Json",
				"JsonUtilities",
				"VirtualProduction", // IUpscalerModularFeature (header-only interface) for FDisplayClusterConfigurationUpscalerSettings
			});
	}
}
