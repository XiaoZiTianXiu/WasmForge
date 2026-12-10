// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;

public class MessageBusTesterEditor : ModuleRules
{
	public MessageBusTesterEditor(ReadOnlyTargetRules Target) : base(Target)
	{
		PublicDependencyModuleNames.AddRange(
			new string[]
			{
			}
		);

		PrivateDependencyModuleNames.AddRange(
			new string[]
			{
				"Core",
				"CoreUObject",
				"DesktopPlatform",
				"EditorStyle",
 				"InputCore",
 				"MessageLog",
				"Projects",
				"RenderCore",
				"Settings",
				"Slate",
				"SlateCore",
				"MessageBusTester",
                "WorkspaceMenuStructure",
				"UdpMessaging",
				"Messaging",
				"Networking"
            }
		);
	}
}
