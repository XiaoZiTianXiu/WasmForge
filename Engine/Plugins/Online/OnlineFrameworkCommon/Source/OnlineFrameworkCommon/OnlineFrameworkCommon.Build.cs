// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;

public class OnlineFrameworkCommon : ModuleRules
{
	public OnlineFrameworkCommon(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = ModuleRules.PCHUsageMode.UseExplicitOrSharedPCHs;

		PublicDependencyModuleNames.AddRange(
			new string[]
			{
				"Core",
				"CoreOnline",
				"CoreUObject",
			});

		if (Target.bCompileAgainstEngine)
		{
			PublicDependencyModuleNames.Add("Engine");
		}

		PrivateDependencyModuleNames.AddRange(
			new string[]
			{
				"OnlineServicesCommonEngineUtils",
				"OnlineServicesInterface",
				"OnlineServicesNull",
				"OnlineServicesOSSAdapter",
				"OnlineSubsystem",
			});
	}
}
