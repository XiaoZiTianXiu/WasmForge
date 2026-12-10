// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;

public class SubsonicEditor : ModuleRules
{
	public SubsonicEditor(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = ModuleRules.PCHUsageMode.UseExplicitOrSharedPCHs;

		PublicDependencyModuleNames.AddRange(
			new string[]
			{
				"Core",
				"CoreUObject"
			}
		);

		PrivateDependencyModuleNames.AddRange(
			new string[]
			{
				"AssetDefinition",
				"AudioEditor",
				"AudioExtensions",
				"AudioMixer",
				"AudioWidgets",
				"BlueprintGraph",
				"ContentBrowser",
				"EditorSubsystem",
				"Engine",
				"GameplayTags",
				"GameplayTagsEditor",
				"GraphEditor",
				"InputCore",
				"KismetCompiler",
				"MetasoundEditor",
				"MetasoundFrontend",
				"MetasoundGraphCore",
				"PropertyBindingUtils",
				"PropertyBindingUtilsEditor",
				"PropertyEditor",
				"Slate",
				"SlateCore",
				"StructUtilsEditor",
				"SubsonicCore",
				"SubsonicEngine",
				"ToolWidgets",
				"UnrealEd"
			}
		);

		bAllowUETypesInNamespaces = true;
	}
}
