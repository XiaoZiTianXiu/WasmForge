// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;

public class IoStoreOnDemand : ModuleRules
{
	public IoStoreOnDemand(ReadOnlyTargetRules Target) : base(Target)
	{
		PrivateDependencyModuleNames.AddRange(
			new string[] {
				"Analytics",
				"Core",
				"CoreUObject",
				"DownlinkBandwidthManager",
				"IndexedCacheStorage",
				"IoStoreHttpClient",
				"IoStoreOnDemandCore",
				"Json",
				"PlatformWriteMonitor",
				"TraceLog"
			}
		);

		CppCompileWarningSettings.UnsafeTypeCastWarningLevel = WarningLevel.Error; 

		if (Target.Platform.IsInGroup(UnrealPlatformGroup.Desktop) &&
			(Target.Type == TargetType.Editor || Target.Type == TargetType.Program))
		{
			PrivateDependencyModuleNames.AddRange(new string[] { "S3Client", "RSA" });
		}

		if (Target.Configuration != UnrealTargetConfiguration.Shipping && Target.Type != TargetType.Program)
		{
			DynamicallyLoadedModuleNames.Add("IoStoreOnDemandDebug");
		}
	}
}
