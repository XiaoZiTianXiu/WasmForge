// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using System.Collections.Generic;
using UnrealBuildTool;

public class ChaosClothAssetUsdDataflowNodes : ModuleRules
{
	public ChaosClothAssetUsdDataflowNodes(ReadOnlyTargetRules Target) : base(Target)
	{	
		PublicDependencyModuleNames.AddRange(
			new string[]
			{
				// ... add other public dependencies that you statically link with here ...
			}
		);

		PrivateDependencyModuleNames.AddRange(
			new string[]
			{
				"AssetTools",
				"Chaos",
				"Core",
				"CoreUObject",
				"ChaosClothAsset",
				"ChaosClothAssetDataflowNodes",
				"ChaosClothAssetEngine",
				"ChaosClothAssetTools",
				"DataflowCore",
				"DataflowEditor",
				"DataflowEngine",
				"DesktopWidgets",  // For SFilePathPicker
				"Engine",
				"MeshDescription",
				"SlateCore",
				"StaticMeshDescription",
				"UnrealEd",
				"UnrealUSDWrapper",
				"USDClasses",	
				"USDSchemas",
				"USDStage",
				"USDStageImporter",
				"USDUtilities",
				// ... add private dependencies that you statically link with here ...
			}
		);

		PrivateIncludePaths.Add(System.IO.Path.Combine(GetModuleDirectory("ChaosClothAssetDataflowNodes"), "Internal"));
	}
}
