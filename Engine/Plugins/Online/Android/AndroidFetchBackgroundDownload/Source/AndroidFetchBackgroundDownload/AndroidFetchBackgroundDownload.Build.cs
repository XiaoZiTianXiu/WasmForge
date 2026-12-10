// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using System.IO;

namespace UnrealBuildTool.Rules
{
	public class AndroidFetchBackgroundDownload : ModuleRules
	{
		public AndroidFetchBackgroundDownload(ReadOnlyTargetRules Target) : base(Target)
		{
			ShortName = "AndroidFBGDL";

			PrivateDependencyModuleNames.AddRange(new string[]
				{
					"Core",
					"CoreUObject",
					"Engine",
					"Launch",
					"AndroidBackgroundService",
					"BackgroundHTTP",
					"BuildSettings",
				});

			if (Target.Platform == UnrealTargetPlatform.Android)
			{
				string PluginPath = Utils.MakePathRelativeTo(ModuleDirectory, Target.RelativeEnginePath);
				AdditionalPropertiesForReceipt.Add("AndroidPlugin", Path.Combine(PluginPath, "AndroidFetchBackgroundDownload_UPL.xml"));
			}
		}
	}
}
