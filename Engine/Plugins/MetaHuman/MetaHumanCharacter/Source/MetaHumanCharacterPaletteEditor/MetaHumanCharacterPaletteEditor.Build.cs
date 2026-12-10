// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using System.IO;
using UnrealBuildTool;

public class MetaHumanCharacterPaletteEditor : ModuleRules
{
	public MetaHumanCharacterPaletteEditor(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = ModuleRules.PCHUsageMode.UseExplicitOrSharedPCHs;

		PublicDependencyModuleNames.AddRange(new string[]
		{

		});

		PrivateDependencyModuleNames.AddRange(new string[]
		{
			"Core",
			"CoreUObject",
			"UnrealEd",
			"EditorSubsystem",
			"Engine",
			"SlateCore",
			"Slate",
			"InputCore",
			"Projects",
			"AssetDefinition",
			"AdvancedPreviewScene",
			"EditorFramework",
			"InteractiveToolsFramework",
			"EditorInteractiveToolsFramework",
			"ToolMenus",
			"PropertyEditor",
			"ContentBrowser",
			"MessageLog",
			"ToolWidgets",
			"Analytics",
			"EngineSettings",
			"MainFrame",

			"MetaHumanCharacterPalette",
			"MetaHumanSDKEditor",
		});

		// PythonScriptPlugin is optional and only used by the tests, which are skipped if it isn't
		// loaded. Including its headers is safe because IPythonScriptPlugin::Get only looks up the
		// module, so this module never links against it.
		PrivateIncludePathModuleNames.AddRange(new string[]
		{
			"PythonScriptPlugin",
		});
	}
}