// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using System.IO;

namespace UnrealBuildTool.Rules
{
	public class InterchangeTestEditor : ModuleRules
	{
		public InterchangeTestEditor(ReadOnlyTargetRules Target) : base(Target)
		{
            PublicDependencyModuleNames.AddRange(
				new string[]
				{
                    "Core",
					"CoreUObject",
					"ContentBrowser",
					"Engine",
					"EditorStyle",
					"InputCore",
					"InterchangeCore",
					"InterchangeTests",
					"LevelEditor",
					"PropertyEditor",
					"ToolMenus",
					"UnrealEd"
				}
			);

			PrivateDependencyModuleNames.AddRange(
				new string[]
				{
					"AssetDefinition",
					"AssetTools",
					"WorkspaceMenuStructure",
					"SlateCore",
					"Slate",
					"AutomationTest"
				}
			);
		}
    }
}
