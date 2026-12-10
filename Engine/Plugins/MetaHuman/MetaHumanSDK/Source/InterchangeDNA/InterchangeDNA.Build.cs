// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;

public class InterchangeDNA : ModuleRules
{
	public InterchangeDNA(ReadOnlyTargetRules Target) : base(Target)
	{
		PublicDependencyModuleNames.AddRange(
			new string[]
			{
				"Core",
				"InterchangeCore",
				"InterchangeCommon",
				"InterchangeEngine",
				"InterchangePipelines",
				"InterchangeImport",
				"InterchangeNodes",
				"LevelSequence",
				"MeshDescription",
				"StaticMeshDescription",
				"SkeletalMeshDescription",
				"RigLogicLib",
				"ToolMenus"
			}
		);	
		
		PrivateDependencyModuleNames.AddRange(
			new string[]
			{
				"CoreUObject",
				"Engine",
				"Slate",
				"SlateCore",
				"RigLogicModule",
				"Projects",
				"ToolMenus",
				"ContentBrowser",
				"ContentBrowserData",
				"MetaHumanSDKEditor",
				"UnrealEd",
				"PhysicsUtilities"
			}
		);
	}
}
