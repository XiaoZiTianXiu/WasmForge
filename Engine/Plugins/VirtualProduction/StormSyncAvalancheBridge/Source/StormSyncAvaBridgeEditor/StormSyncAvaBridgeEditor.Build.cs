// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;

public class StormSyncAvaBridgeEditor : ModuleRules
{
	public StormSyncAvaBridgeEditor(ReadOnlyTargetRules Target) : base(Target)
	{
		PublicDependencyModuleNames.AddRange(
			new string[]
			{
				"Core"
			}
		);

		PrivateDependencyModuleNames.AddRange(
			new string[]
			{
				"AvalancheMedia",
				"AvalancheMediaEditor",
				"CoreUObject",
				"EditorFramework",
				"Engine",
				"Slate",
				"SlateCore",
				"StormSyncAvaBridge",
				"StormSyncCore",
				"StormSyncEditor",
				"StormSyncTransportCore",
				"StormSyncTransportClient",
				"StormSyncTransportServer",
			}
		);

		ShortName = "StScAvBridEd";
	}
}
