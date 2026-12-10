// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using System.IO;
using UnrealBuildTool;

namespace UnrealBuildTool.Rules
{
	public class DynamicWindEditor : ModuleRules
	{
		public DynamicWindEditor(ReadOnlyTargetRules Target) : base(Target)
		{
			PrivateIncludePaths.AddRange(
				new string[] {
					Path.Combine(GetModuleDirectory("Renderer"), "Private"),
					Path.Combine(PluginDirectory, "Shaders")
				}
			);

			PrivateDependencyModuleNames.AddRange(
				new string[]
				{
					"AssetRegistry",
					"AssetTools",
					"Core",
					"CoreUObject",
					"EditorFramework",
					"EditorStyle",
					"Engine",
					"Projects",
					"PropertyEditor",
					"RHI",
					"Slate",
					"Slate",
					"SlateCore",
					"TargetPlatform",
					"UnrealEd",
					"SourceControl",
					"MeshDescription",
					"ImageCore",
					"StaticMeshDescription",
					"SkeletalMeshDescription",
					"Json",
					"JsonUtilities",
					"Persona",
					"AnimationEditMode",
					"ApplicationCore",
					"SkeletalMeshEditor",
					"WorkspaceMenuStructure",
					"InputCore",
					"UnrealUSDWrapper",
					"USDUtilities",
					"InterchangeCore",
					"InterchangeEngine",
					"InterchangeFactoryNodes",
					"InterchangeNodes",
					"InterchangeOpenUSDImport"
				}
			);

			PublicDependencyModuleNames.AddRange(
				new string[]
				{
					"EditorSubsystem",
					"DynamicWind",
				}
			);

			PrivateIncludePathModuleNames.AddRange(
				new string[] {
					"DerivedDataCache",
				}
			);
		}
	}
}
