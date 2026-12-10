// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;

public class UGSCore : ModuleRules
{
	public UGSCore(ReadOnlyTargetRules Target) : base(Target)
	{
		// UGS Shared library public includes
		PublicIncludePaths.Add("Programs/UGSCore/");

		PublicDependencyModuleNames.Add("Core");

		PrivateDependencyModuleNames.AddRange(
			new string[]
			{
				"Core",
				"Json"
			}
		);

		PrivateIncludePaths.AddRange(
			new string[]
			{
			});

		bEnableExceptions = false;
		bUseRTTI = false;
	}
}
