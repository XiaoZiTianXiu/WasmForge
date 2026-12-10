// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;

public class IoStoreOnDemandUtilities : ModuleRules
{
	public IoStoreOnDemandUtilities(ReadOnlyTargetRules Target) : base(Target)
	{
		PrivateDependencyModuleNames.AddRange(
			new string[] {
				"Core",
				"IoStoreOnDemand",
				"IoStoreOnDemandCore",
				"IoStoreHttpClient",
				"Json",
				"TraceLog"
			}
		);

		CppCompileWarningSettings.UnsafeTypeCastWarningLevel = WarningLevel.Error; 

		if (Target.Platform.IsInGroup(UnrealPlatformGroup.Desktop) &&
			(Target.Type == TargetType.Editor || Target.Type == TargetType.Program))
		{
			PrivateDependencyModuleNames.AddRange(
				new string[] {
					"RSA", 
					"S3Client", 
					"SSL"
				}
			);
		}
	}
}
