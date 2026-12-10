// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;

public class VerseProgramHostServices : ModuleRules
{
	public VerseProgramHostServices(ReadOnlyTargetRules Target) : base(Target)
	{
		// NOTE: (yiliang.siew) This is now required to be set in order to bring in headers for macOS with the new portable toolchain.
		bRequiresPlatformSDK = true;
		bRequiresImplementModule = false;

		PublicDependencyModuleNames.AddRange(
			new string[] {
				"VerseCompiler",
				"uLangCore",
			}
		);

		if (Target.Platform == UnrealTargetPlatform.Linux)
		{
			PublicSystemLibraries.Add("dl");
		}
		if (Target.Platform == UnrealTargetPlatform.Mac)
		{
			PublicFrameworks.Add("Foundation");
		}

		CppCompileWarningSettings.SwitchUnhandledEnumeratorWarningLevel = WarningLevel.Error;
		CppCompileWarningSettings.UnsafeTypeCastWarningLevel = WarningLevel.Error;
	}
}
