// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;

public class uLangUE : ModuleRules
{
	public uLangUE( ReadOnlyTargetRules Target ) : base(Target)
	{
		BinariesSubFolder = "NotForLicensees";

		PublicDependencyModuleNames.AddRange(new string[]{
			"uLangCore",
		});

		PrivateDependencyModuleNames.AddRange(new string[]{
			"Core",
			"CoreUObject",
			"VerseCompiler",
		});

		CppCompileWarningSettings.SwitchUnhandledEnumeratorWarningLevel = WarningLevel.Error;
		CppCompileWarningSettings.UnsafeTypeCastWarningLevel = WarningLevel.Error;
	}
}
