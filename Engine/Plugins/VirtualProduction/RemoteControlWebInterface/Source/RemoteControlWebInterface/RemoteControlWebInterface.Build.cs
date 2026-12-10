// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;

public class RemoteControlWebInterface : ModuleRules
{
	public RemoteControlWebInterface(ReadOnlyTargetRules Target) : base(Target)
	{
		ShortName = "RCWebIntf";

		PublicDependencyModuleNames.AddRange(
			new string[]
			{
				"Core",
				"CoreUObject",
				"Engine",
				"Slate",
				"SlateCore",
				"Projects",
				"RemoteControl",
				"Sockets",
				"WebRemoteControl",
				"WebSocketNetworking",
			}
		);

		PrivateDependencyModuleNames.AddRange(
			new string[] 
			{
				"RemoteControlCommon",
				"Serialization",
			}
		);


		if (Target.Type == TargetType.Editor)
		{
			PrivateDependencyModuleNames.AddRange(
				new string[] 
				{
					"DeveloperSettings",
					"EditorStyle",
					"EditorWidgets",
					"PropertyEditor",
					"RemoteControl",
					"RemoteControlLogic",
					"RemoteControlUI",
					"Settings",
					"UnrealEd",
					"ToolWidgets",
				}
			);
		}
	}
}
