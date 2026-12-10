// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;

namespace UnrealBuildTool.Rules
{
	public class WaveformTransformationsWidgets : ModuleRules
	{
		public WaveformTransformationsWidgets(ReadOnlyTargetRules Target) : base(Target)
		{
			PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;

			PublicDependencyModuleNames.AddRange(
				new string[] {
					"AudioExtensions",
					"AudioWidgets",
					"ContentBrowser",
					"Core",
					"CoreUObject",
					"DeveloperSettings",
					"EditorStyle",
					"Engine",
					"InputCore",
					"PropertyEditor",
					"Slate",
					"SignalProcessing",
					"SlateCore", 
					"ToolMenus", 
					"UnrealEd",
					"UMG",
					"WaveformTransformations",
				}
			);
		}
	}
}