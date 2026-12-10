// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;

public class DataflowAgent : ModuleRules
{
	public DataflowAgent(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = ModuleRules.PCHUsageMode.UseExplicitOrSharedPCHs;
		bTreatAsEngineModule = true;

		PublicDependencyModuleNames.AddRange(
			new string[]
			{
				"Core",
				"CoreUObject",
				"Engine",
				"ToolsetRegistry",
				"ToolsetRegistryEditor",
				"DataflowCore",
				"DataflowEngine",
				"Projects",
			}
		);

		PrivateDependencyModuleNames.AddRange(
			new string[]
			{
				"CoreUObject",
				"Engine",
				"UnrealEd",
				"DataflowEditor",
				"AssetTools",
				"AssetRegistry",
				"Json",
				"JsonUtilities",
				"EditorSubsystem",
				"GraphEditor",
				"Kismet",
				"PropertyEditor",
			}
		);
	}
}
