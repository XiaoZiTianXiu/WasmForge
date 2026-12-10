// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using System.IO;
using UnrealBuildTool;

public class DisplayClusterLaunchEditor : ModuleRules
{
	public DisplayClusterLaunchEditor(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = ModuleRules.PCHUsageMode.UseExplicitOrSharedPCHs;

		PublicDependencyModuleNames.AddRange(
			new string[]
			{
				"AsyncFunctionResult",
				"Core",
				"CoreUObject",
				"EditorSubsystem",
				"Engine",
				"OutputLog", 
				"PlacementMode"
			}
			);
			
		PrivateDependencyModuleNames.AddRange(
			new string[]
			{
				"AssetRegistry",
				"AssetTools",
				"Concert",
				"ConcertClient",
				"ConcertTransport",
				"ConcertSyncClient",
				"ConsoleVariablesEditor",
				"ConsoleVariablesEditorRuntime",
				"ContentBrowser",
				"DisplayCluster",
				"DisplayClusterConfiguration",
				"EditorStyle",
				"EditorWidgets",
				"InputCore",
				"Kismet",
				"Messaging",
				"MultiUserClient",
				"Networking",
				"Projects",
				"PropertyEditor",
				"Slate",
				"SlateCore",
				"ToolMenus", 
				"ToolWidgets",
				"UdpMessaging",
				"UnrealEd",
				"WorkspaceMenuStructure"
			}
		);
	}
}
