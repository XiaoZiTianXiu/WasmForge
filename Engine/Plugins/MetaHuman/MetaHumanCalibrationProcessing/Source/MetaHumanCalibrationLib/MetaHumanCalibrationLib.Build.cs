// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;
using System.IO;

public class MetaHumanCalibrationLib : ModuleRules
{
	public MetaHumanCalibrationLib(ReadOnlyTargetRules Target) : base(Target)
	{
		IWYUSupport = IWYUSupport.None;
		CppCompileWarningSettings.UndefinedIdentifierWarningLevel = WarningLevel.Off;
		CppCompileWarningSettings.ShadowVariableWarningLevel = WarningLevel.Warning;
		bUseUnity = false;

		PublicDependencyModuleNames.AddRange(new string[] {
		});

		PrivateDependencyModuleNames.AddRange(new string[] 
		{
			"Core",
			"OpenCVHelper",
			"OpenCV",
			"ImageCore",
			"Eigen",
			"CaptureDataCore",
			"RigLogicLib"
		});

		if (Target.Type == TargetType.Editor)
		{
			PrivateDependencyModuleNames.Add("UnrealEd");
		}

		PrivateIncludePaths.AddRange(new string[]
		{
			Path.Combine(ModuleDirectory, "Private/api"),
			Path.Combine(ModuleDirectory, "Private/carbon/include"),
			Path.Combine(ModuleDirectory, "Private/nls/include"),
			Path.Combine(ModuleDirectory, "Private/calib/include"),
			Path.Combine(ModuleDirectory, "Private/rig/include"),
			Path.Combine(ModuleDirectory, "Private/robustfeaturematcher/include"),
			Path.Combine(ModuleDirectory, "Private/resourceloader/include")
		});

		PrivateDefinitions.Add("TITAN_DYNAMIC_API");
		PrivateDefinitions.Add("CALIB_DYNAMIC_API");
		PrivateDefinitions.Add("EIGEN_MPL2_ONLY");
		PrivateDefinitions.Add("TITAN_NAMESPACE=calibrationlib::epic::nls");
		PrivateDefinitions.Add("TITAN_API_NAMESPACE=calibrationlib::titan::api");

		PrivateDefinitions.Add("CARBON_ENABLE_SSE=0");
		PrivateDefinitions.Add("CARBON_ENABLE_AVX=0"); // CARBON_ENABLE_AVX does not work with Windows clang build

		// This module uses exceptions in the core tech libs, so they must be enabled here
		bEnableExceptions = true;

		// AutoRTFM cannot be used with exceptions.
		bDisableAutoRTFMInstrumentation = true;
	}
}
