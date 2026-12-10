// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;

public class MetaHumanCore : ModuleRules
{
	public MetaHumanCore(ReadOnlyTargetRules Target) : base(Target)
	{
		bRequiresPlatformSDK = true;
		
		PublicDependencyModuleNames.AddRange(new string[]
		{
			"Core",
			"CoreUObject",
			"Engine",
			"RigLogicLib",
			"RigLogicModule",
			"CaptureDataCore",
			"MetaHumanCoreTech",
		});

		PrivateDependencyModuleNames.AddRange(new string[]
		{
			"Slate",
			"SlateCore",
			"Projects",
			"ImgMedia",
			"Json",
			"JsonUtilities",
			"CameraCalibrationCore",
			"RHI",
		});

		if (Target.Type == TargetType.Editor)
		{
			PrivateDependencyModuleNames.Add("UnrealEd");
		}

		PrivateDefinitions.Add("CORE_BUILD_SHARED");
	}
}
