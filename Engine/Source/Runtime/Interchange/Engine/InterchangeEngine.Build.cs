// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;

public class InterchangeEngine : ModuleRules
{
	public InterchangeEngine(ReadOnlyTargetRules Target) : base(Target)
	{
		bTreatAsEngineModule = true;
		PublicDependencyModuleNames.AddRange(
			new string[] {
				"Core",
				"CoreUObject",
				"Engine",
				"InterchangeCore"
			}
		);

		PrivateDependencyModuleNames.AddRange(
			new string[] {
				"AssetRegistry",
				"SlateCore",
				"Slate",
				"DeveloperSettings",
				"Json",
				"JsonUtilities",
				"MeshDescription",
				"SkeletalMeshDescription",
			}
		);

		if (Target.bBuildEditor)
		{
			PrivateDependencyModuleNames.AddRange(
				new string[]
				{
					"SkeletalMeshUtilitiesCommon",
				}
			);
		}
	}
}
