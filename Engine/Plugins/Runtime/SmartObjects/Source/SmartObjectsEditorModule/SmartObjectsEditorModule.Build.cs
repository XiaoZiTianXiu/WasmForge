// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

namespace UnrealBuildTool.Rules
{
	public class SmartObjectsEditorModule : ModuleRules
	{
		public SmartObjectsEditorModule(ReadOnlyTargetRules Target) : base(Target)
		{
			CppCompileWarningSettings.UnsafeTypeCastWarningLevel = WarningLevel.Warning;

			PublicIncludePaths.AddRange(
			new string[] {
			}
			);

			PublicDependencyModuleNames.AddRange(
			new string[] {
				"AdvancedPreviewScene",
				"Core",
				"CoreUObject",
				"EditorSubsystem",
				"Engine",
				"GameplayTags",
				"PropertyBindingUtils",
				"SmartObjectsModule",
				"SourceControl",
				"UnrealEd",
				"WorldConditions",
			}
			);

			PrivateDependencyModuleNames.AddRange(
			new string[] {
				"ApplicationCore",
				"AssetDefinition",
				"BlueprintGraph",
				"ComponentVisualizers",
				"InputCore",
				"PropertyAccessEditor",
				"PropertyBindingUtilsEditor",
				"PropertyEditor",
				"RenderCore",
				"Slate",
				"SlateCore",
				"StructUtilsEditor",
				"ToolWidgets",
				"ToolMenus"
			}
			);
		}

	}
}
