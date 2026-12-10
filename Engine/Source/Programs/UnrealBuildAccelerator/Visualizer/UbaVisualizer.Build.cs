// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;

[SupportedPlatforms(UnrealPlatformClass.Desktop)]
public class UbaVisualizer : ModuleRules
{
	public UbaVisualizer(ReadOnlyTargetRules Target) : base(Target)
	{
		PrivatePCHHeaderFile = "../Core/Public/UbaCorePch.h";

		bRequiresPlatformSDK = true;

		CppCompileWarningSettings.UnsafeTypeCastWarningLevel = WarningLevel.Error;
		StaticAnalyzerDisabledCheckers.Clear();

		PrivateDependencyModuleNames.AddRange(new string[] {
			"UbaCommon",
		});

		if (Target.Platform == UnrealTargetPlatform.Mac)
		{
			PublicFrameworks.AddRange([
				"Cocoa",
				"AppKit",
				"QuartzCore"
			]);
		}

		if (Target.Platform == UnrealTargetPlatform.Linux)
		{
			// Headers already distributed with the engine, not a link dependency.
			// Desktop libraries are resolved on the runtime system with dlopen.
			// No WSL, host development packages, scanner or generated SDK inputs.
			PrivateIncludePathModuleNames.Add("FreeType2");
			PublicSystemLibraries.Add("dl");
		}
	}
}
