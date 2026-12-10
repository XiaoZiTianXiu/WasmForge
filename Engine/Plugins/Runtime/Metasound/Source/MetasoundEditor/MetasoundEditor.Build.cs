// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;
using System.IO;

namespace UnrealBuildTool.Rules
{
	public class MetasoundEditor : ModuleRules
	{
		public MetasoundEditor(ReadOnlyTargetRules Target) : base(Target)
		{
			PrivateDependencyModuleNames.AddRange
			(
				new string[]
				{
					"AssetTools",
					"AppFramework",
					"AudioExtensions",
					"AudioSynesthesia",
					"ContentBrowser",
					"ContentBrowserAssetDataSource",
					"ContentBrowserData",
					"EditorWidgets",
					"Json",
					"Kismet",
					"KismetWidgets",
					"MetasoundEngine",
					"MetasoundFrontend",
					"MetasoundGenerator",
					"MetasoundGraphCore",
					"MetasoundStandardNodes",
					"Projects",
					"SignalProcessing",
					"SubobjectEditor",
					"ToolMenus",
					"ToolWidgets",
					"WaveTable",
					"WaveTableEditor"
				}
			);

			PublicDependencyModuleNames.AddRange
			(
				new string[]
				{
					"ApplicationCore",
					"AsyncFunctionResult",
					"AudioAnalyzer",
					"AudioEditor",
					"AudioMixer",
					"AudioWidgets",
					"AssetDefinition",
					"ClassViewer",
					"ContentBrowser",
					"Core",
					"CoreUObject",
					"DetailCustomizations",
					"EditorFramework",
					"EditorStyle",
					"EditorSubsystem",
					"Engine",
					"GraphEditor",
					"InputCore",
					"ModelViewViewModel",
					"PropertyEditor",
					"RenderCore",
					"Slate",
					"SlateCore",
					"StructUtilsEditor",
					"UMG",
					"UnrealEd"
				}
			);
		}
	}
}
