// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;
using System.IO;

namespace UnrealBuildTool.Rules
{
	public class WaveformEditor : ModuleRules
	{
		public WaveformEditor(ReadOnlyTargetRules Target) : base(Target)
		{
			PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;

			PublicDependencyModuleNames.AddRange(
				new string[]
				{
					"AssetRegistry",
					"AudioExtensions",
					"AudioSynesthesiaCore",
					"AudioWidgets",
					"Core",
					"CoreUObject",
					"ContentBrowser",
					"DeveloperSettings",
					"EditorScriptingUtilities",
					"EditorStyle",
					"EditorSubsystem",
					"Engine",
					"InputCore",
					"SignalProcessing",
					"Slate",
					"SlateCore",
					"ToolMenus",
					"UnrealEd",
					"WaveformEditorWidgets",
					"WaveformTransformations",
					"WaveformTransformationsWidgets"
				}
			);

			PrivateDependencyModuleNames.AddRange(
				new string[]
				{
					"AssetDefinition",
					"AudioEditor",
					"ClassViewer",
					"PropertyEditor",
				}
			);
		}
	}
}
