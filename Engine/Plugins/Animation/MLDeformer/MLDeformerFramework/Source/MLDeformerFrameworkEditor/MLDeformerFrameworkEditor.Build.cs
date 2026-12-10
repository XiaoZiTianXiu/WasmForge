// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

namespace UnrealBuildTool.Rules
{
	public class MLDeformerFrameworkEditor : ModuleRules
	{
		public MLDeformerFrameworkEditor(ReadOnlyTargetRules Target) : base(Target)
		{
			PrivateIncludePaths.AddRange(
				new string[] 
				{
				}
			);

			PublicDependencyModuleNames.AddRange(
				new string[]
				{
					"Core",
					"CoreUObject",
					"EditorSubsystem",
					"ToolsetCore",
					"SequencerWidgets"
				}
			);

			PublicIncludePathModuleNames.AddRange(
				new string[]
				{
					"GeometryCache",
				}
			);

			PrivateDependencyModuleNames.AddRange(
				new string[]
				{
					"InputCore",
					"EditorFramework",
					"UnrealEd",
					"AssetTools",
					"AsyncFunctionResult",
					"Engine",
					"Slate",
					"SlateCore",
					"EditorStyle",
					"Persona",
					"MLDeformerFramework",
					"Projects",
					"PropertyEditor",
					"AnimationEditMode",
					"AnimGraph",
					"ToolWidgets",
					"EditorWidgets",
					"GeometryCache",
					"TimeManagement",
					"RenderCore",
					"RHI",
					"Json",
					"JsonUtilities",
					"AssetDefinition",
					"SkeletalMeshDescription",
					"ApplicationCore",
					"PythonScriptPlugin",
					"EditorInteractiveToolsFramework",
					"InteractiveToolsFramework",
					"MeshModelingTools",
					"MeshModelingToolsEditorOnly",
					"MeshModelingToolsEditorOnlyExp",
					"MeshModelingToolsExp",
					"ModelingComponentsEditorOnly",
					"ModelingToolsEditorMode",
					"ModelingComponents",
					"SkeletalMeshEditor",
					"SkeletalMeshUtilitiesCommon",
					"WidgetRegistration",
					"StatusBar"
				}
			);

			PublicIncludePathModuleNames.AddRange(
				new string[]
				{
					"Persona",
				}
			);
		}
	}
}
