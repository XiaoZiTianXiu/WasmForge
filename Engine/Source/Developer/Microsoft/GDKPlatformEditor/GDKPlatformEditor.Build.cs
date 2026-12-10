// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;

public class GDKPlatformEditor : ModuleRules
{
	public GDKPlatformEditor(ReadOnlyTargetRules Target) : base(Target)
	{
		PrivateDependencyModuleNames.AddRange(
			new string[] {
				"Core",
				"CoreUObject",
				"InputCore",
				"Engine",
				"MainFrame",
				"Slate",
				"SlateCore",
				"PropertyEditor",
				"SharedSettingsWidgets",
				"SourceControl",
				"UnrealEd",
				"DeveloperToolSettings",
				"XmlParser",
				"Projects",
				"ToolWidgets",
            }
		);

		PrivateIncludePathModuleNames.AddRange(
			new string[] {
				"Settings",
			}
		);

		PublicIncludePathModuleNames.AddRange(
			new string[] {
				"PropertyEditor",
			}
		);

		RuntimeDependencies.Add("$(EngineDir)/Binaries/DotNET/Microsoft/PartnerCenterTool/*");
	}
}
