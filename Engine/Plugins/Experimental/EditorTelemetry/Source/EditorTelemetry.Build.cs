// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

namespace UnrealBuildTool.Rules
{
	public class EditorTelemetry : ModuleRules
	{
		public EditorTelemetry(ReadOnlyTargetRules Target) : base(Target)
		{
			PublicDependencyModuleNames.AddRange(
				new string[] {
					"Core"
				}
			);

			PrivateDependencyModuleNames.AddRange(
				new string[] {
					"CoreUObject",
					"Analytics",
					"TelemetryUtils",
					"AssetRegistry",
					"Engine",
					"UnrealEd",
					"HTTP",
					"Json",
					"StudioTelemetry",
					"DerivedDataCache",
					"Zen",
					"ContentBrowser",
					"ContentBrowserData",
				}
			);

			PrivateIncludePathModuleNames.AddRange([
				"DataValidation"
			]);
		}
	}
}
