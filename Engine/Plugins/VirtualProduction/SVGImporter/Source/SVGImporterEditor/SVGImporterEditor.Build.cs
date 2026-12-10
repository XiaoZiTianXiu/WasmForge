// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using System.IO;
using UnrealBuildTool;

public class SVGImporterEditor : ModuleRules
{
	public SVGImporterEditor(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = ModuleRules.PCHUsageMode.UseExplicitOrSharedPCHs;

		AddEngineThirdPartyPrivateStaticDependencies(Target, "Nanosvg");

		PublicDependencyModuleNames.AddRange(
			new string[]
			{
				"Core",
			}
		);

		PrivateDependencyModuleNames.AddRange(
			new string[]
			{
				"ApplicationCore",
				"AssetDefinition",
				"AssetTools",
				"ContentBrowser",
				"CoreUObject",
				"DetailCustomizations",
				"EditorFramework",
				"Engine",
				"InputCore",
				"LevelEditor",
				"Projects",
				"PropertyEditor",
				"pugixml",
				"RenderCore",
				"RHI",
				"Slate",
				"SlateCore",
				"SVGImporter",
				"ToolMenus",
				"TypedElementRuntime",
				"UnrealEd",
				"XmlParser",
			}
		);
	}
}
