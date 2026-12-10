// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using System.IO;

namespace UnrealBuildTool.Rules
{
	public class InterchangeEditor : ModuleRules
	{
		public InterchangeEditor(ReadOnlyTargetRules Target) : base(Target)
		{
            PublicDependencyModuleNames.AddRange(
				new string[]
				{
                    "Core",
					"CoreUObject",
					"Engine",
					"UnrealEd",
				}
			);

			PrivateDependencyModuleNames.AddRange(
				new string[]
				{
					"AssetDefinition",
					"AssetTools",
					"ContentBrowser",
					"EditorSubsystem",
					"InterchangeCommonParser",
					"InterchangeCore",
					"InterchangeEngine",
					"InterchangeFactoryNodes",
					"InterchangeFbxParser",
					"InterchangeImport",
					"InterchangeNodes",
					"InterchangePipelines",
					"LevelEditor",
					"MessageLog",
					"Slate",
					"SlateCore",
					"InputCore", // Translator settings customizations
					"Slate", // Translator settings customizations
					"ToolMenus",
				}
			);
		}
    }
}
