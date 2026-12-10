// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;
using System.IO;

public class CustomizableObjectEditor : ModuleRules
{

	public CustomizableObjectEditor(ReadOnlyTargetRules TargetRules) : base(TargetRules)
	{
		ShortName = "MuCOE";

		DefaultBuildSettings = BuildSettingsVersion.Latest;
		//bUseUnity = false;

		PrivateIncludePathModuleNames.AddRange(
			new string[] { 
				"AssetRegistry", 
				"MeshUtilities",
				"SkeletonEditor",
				"WorkspaceMenuStructure",
				"MessageLog",
			}
		);

		PrivateDependencyModuleNames.AddRange(
			new string[] {
				"Core",
				"CoreUObject",
				"ImageCore",
				"Engine",
				
				"Slate",
				"SlateCore",
				"EditorWidgets",
				"ApplicationCore",
				"RenderCore",
				"RHI",
				"UnrealEd",
				"TargetPlatform",
				"RawMesh",
				"LevelEditor",
				"AssetTools",
				"GraphEditor",
				"MaterialEditor",
				"InputCore",
				"Kismet",
				"BlueprintGraph",
				"AdvancedPreviewScene",
				"AppFramework",
				"Projects",
				"ClothingSystemRuntimeCommon",
				"ClothingSystemRuntimeInterface",
				"DeveloperToolSettings",
				"ToolMenus",
				"ToolWidgets",
				"EditorFramework",
				"EditorViewport",
				"UMG",
				"Persona",
				"CurveEditor",
				"AnimGraphRuntime",
				"AnimGraph",

				"MutableRuntime",
				"MutableTools",
				"GameplayTags",
				
				"AssetDefinition",
				"ContentBrowser",
				"ContentBrowserData",
				
				"TextureCompressor",
				"TextureBuildUtilities",
				"ImageCore",
				"KismetWidgets",
				"MeshDescription",
				"StructUtilsEditor",

				"GeometryFramework",
				"GeometryCore",

				"EditorStyle",
			}
		);


		DynamicallyLoadedModuleNames.AddRange(
			new string[] {
				"MainFrame",
				"SceneOutliner",
				"ClassViewer",
				"WorkspaceMenuStructure",
			}
		);


		PublicDependencyModuleNames.AddRange(
			new string[] {
				"PropertyEditor",
				"CustomizableObject",
				"DerivedDataCache",
				"MutableTools",
				"EditorSubsystem", // UCustomizableObjectScriptingSubsystem
				"ToolsetCore",     // UCustomizableObjectScriptingSubsystem is also an AI agent toolset (IToolsetProvider)
				"AsyncFunctionResult", // UCustomizableObjectScriptingCompileAsyncResult
			}
		);
	}
}
