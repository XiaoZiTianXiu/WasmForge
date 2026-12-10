// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;

public class EpicStageApp : ModuleRules
{
	public EpicStageApp(ReadOnlyTargetRules Target) : base(Target)
	{
		PublicDependencyModuleNames.AddRange(
			new string[] {
				"Core",
				"CoreUObject",
				"Serialization"
			}
		);

		PrivateDependencyModuleNames.AddRange(
			new string[] {
				"DeveloperSettings",
				"DiscoveryBeaconReceiver",
				"DisplayCluster",
				"DisplayClusterLightCardEditorShaders",
				"DisplayClusterLightCardExtender",
				"DisplayClusterScenePreview",
				"Engine",
				"ImageWrapper",
				"Networking",
				"RemoteControl",
				"RemoteControlCommon",
				"RHI",
				"Sockets",
				"WebRemoteControl"
			}
		);

		if (Target.Type == TargetType.Editor)
		{
			PrivateDependencyModuleNames.AddRange(
				new string[] {
					"DisplayClusterLightCardEditor",
					"UnrealEd",
				}
			);
		}
	}
}
