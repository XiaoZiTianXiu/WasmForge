// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

namespace UnrealBuildTool.Rules
{
	[SupportedTargetTypes(TargetType.Editor, TargetType.Program)]
	public class InternationalizationSettings : ModuleRules
	{
		public InternationalizationSettings(ReadOnlyTargetRules Target) : base(Target)
		{
			PrivateDependencyModuleNames.AddRange(
				new string[] {
					"Core",
					"CoreUObject",
					"InputCore",
					"Engine",
					"Slate",
					"SlateCore",
					"AppFramework",
					"PropertyEditor",
					"Localization",
				}
			);

			PrivateIncludePathModuleNames.AddRange(
				new string[] {
				}
			);

			DynamicallyLoadedModuleNames.AddRange(
				new string[] {
					"SettingsEditor"
				}
			);
		}
	}
}
