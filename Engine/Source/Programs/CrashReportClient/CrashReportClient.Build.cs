// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;

public class CrashReportClient : ModuleRules
{
	public CrashReportClient(ReadOnlyTargetRules Target) : base(Target)
	{
		bRequiresPlatformSDK = true;

		PublicIncludePathModuleNames.Add("Launch");

		PrivateDependencyModuleNames.AddRange(
			new string[] 
			{
				"Core",
				"CoreUObject",
				"ApplicationCore",
				"CrashReportCore",
				"HTTP",
				"Json",
				"Projects",
				"PakFile",
				"XmlParser",
				"Analytics",
				"AnalyticsET",
				"DesktopPlatform",
				"LauncherPlatform",
				"InputCore",
				"Slate",
				"SlateCore",
				"StandaloneRenderer",
				"MessageLog",
			}
		);

		if (Target.Configuration != UnrealTargetConfiguration.Shipping)
		{
			PrivateIncludePathModuleNames.AddRange(
				new string[] {
				"SlateReflector",
				}
			);

			DynamicallyLoadedModuleNames.AddRange(
				new string[] {
				"SlateReflector",
				}
			);
		}

		PrivateDefinitions.AddRange(
			new string[]
			{
				"CRASH_REPORT_WITH_MTBF=1",
			}
		);
	}
}
