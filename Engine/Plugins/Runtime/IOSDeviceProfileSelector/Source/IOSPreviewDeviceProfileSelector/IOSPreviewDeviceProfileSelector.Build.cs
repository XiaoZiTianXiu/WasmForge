// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
using System.IO;
using UnrealBuildBase;

namespace UnrealBuildTool.Rules
{
	public class IOSPreviewDeviceProfileSelector : ModuleRules
	{
		public IOSPreviewDeviceProfileSelector(ReadOnlyTargetRules Target) : base(Target)
		{
			PublicDependencyModuleNames.AddRange(
				new string[]
				{
					"Core",
					"RHI",
				}
				);

			PrivateDependencyModuleNames.AddRange(
				new string[]
				{
					"Core",
					"CoreUObject",
					"Engine",
					"Json",
					"JsonUtilities",
					"PIEPreviewDeviceSpecification",
					"Projects",
				}
				);


			if (IsPlatformAvailable(UnrealTargetPlatform.IOS) && (Target.Type == TargetType.Editor) && (Target.Platform == UnrealTargetPlatform.Win64 || (Target.Platform == UnrealTargetPlatform.Mac)))
			{
				PrivateDefinitions.Add("WITH_IOS_DEVICE_DETECTION=1");
				PublicIncludePathModuleNames.Add("IOSTargetPlatformControls");
				PrivateDependencyModuleNames.Add("IOSTargetPlatformControls");
			}
			else 
			{
				PrivateDefinitions.Add("WITH_IOS_DEVICE_DETECTION=0");
			}
		}
	}
}
