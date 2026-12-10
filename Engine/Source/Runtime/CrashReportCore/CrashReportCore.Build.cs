// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;

public class CrashReportCore : ModuleRules
{
	public CrashReportCore( ReadOnlyTargetRules Target ) : base(Target)
	{
		bRequiresPlatformSDK = true;

		PublicDependencyModuleNames.AddRange(
			new string[] {
				"Core",
                "XmlParser",
                "Analytics",
                "AnalyticsET",
				"HTTP",
                "Json",
           }
        );

		if (Target.Type != TargetType.Editor)
        {
            PrecompileForTargets = PrecompileTargetsType.None;
        }

        if (Target.Type == TargetType.Game || Target.Type == TargetType.Client || Target.Type == TargetType.Program)
        {
			PublicDependencyModuleNames.Add("CrashDebugHelper");
			PublicDefinitions.Add("WITH_CRASHREPORTER=1");
		}
		else
        {
			PublicDefinitions.Add("WITH_CRASHREPORTER=0");
		}
    }
}
