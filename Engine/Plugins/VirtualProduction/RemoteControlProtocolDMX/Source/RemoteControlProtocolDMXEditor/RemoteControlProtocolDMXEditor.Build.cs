// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;

public class RemoteControlProtocolDMXEditor : ModuleRules
{
	public RemoteControlProtocolDMXEditor(ReadOnlyTargetRules Target) : base(Target)
	{
		ShortName = "RCPDMXEditor";

		PublicDependencyModuleNames.AddRange(
			new string[] {}
		);
		
        PrivateDependencyModuleNames.AddRange(
			new string[] {
				"Core",
				"CoreUObject",
				"DMXEditor",
				"DMXProtocol",
				"DMXRuntime",
				"DMXProtocolEditor",
				"Engine",
				"InputCore",
				"PropertyEditor",
				"RemoteControl",
				"RemoteControlProtocol",
				"RemoteControlProtocolDMX",
				"RemoteControlUI",
				"RemoteControlProtocolWidgets",
				"Slate",
				"SlateCore",
				"ToolMenus",
				"UnrealEd"
			}
		);
    }
}
