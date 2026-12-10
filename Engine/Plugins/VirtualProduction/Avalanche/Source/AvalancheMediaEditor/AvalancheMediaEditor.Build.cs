// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;

public class AvalancheMediaEditor : ModuleRules
{
	public AvalancheMediaEditor(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = ModuleRules.PCHUsageMode.UseExplicitOrSharedPCHs;

		PublicDependencyModuleNames.AddRange(
			new string[]
			{
				"AvalancheCore",
				"AvalancheMedia",
				"Core",
				"CoreUObject",
				"DeveloperSettings",
				"Engine",
				"MediaIOCore",
			}
		);

		PrivateDependencyModuleNames.AddRange(
			new string[]
			{
				"ApplicationCore",
				"AssetDefinition",
				"AssetTools",
				"Avalanche",
				"AvalancheEditorCore",
				"AvalancheRemoteControl",
				"AvalancheTag",
				"ContentBrowser",
				"EditorWidgets",
				"GraphEditor",
				"InputCore",
				"Json",
				"JsonSerialization",
				"JsonUtilities",
				"Kismet",
				"MediaIOEditor",
				"Messaging",
				"Projects",
				"PropertyEditor",
				"RHI",
				"RemoteControl",
				"RemoteControlLogic",
				"RemoteControlUI", 
				"RenderCore",
				"Serialization",
				"Slate",
				"SlateCore",
				"ToolMenus",
				"ToolWidgets",
				"UnrealEd",
				"XmlSerialization",
			}
		);
	}
}
