// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;

public class ChaosRigidAssetEditor : ModuleRules
{
	public ChaosRigidAssetEditor(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = ModuleRules.PCHUsageMode.UseExplicitOrSharedPCHs;
		
		PublicDependencyModuleNames.AddRange(
			new string[]
			{
				"Core",
				"Engine",
				"UnrealEd",
				"SlateCore",
				"Slate",
				"DataflowCore",
				"DataflowEngine",
				"DataflowEnginePlugin",
				"DataflowEditor",
				"ChaosRigidAssetEngine",
				"ChaosRigidAssetNodes",
				"PhysicsAssetEditor"
			}
		);
		
		
		PrivateDependencyModuleNames.AddRange(
			new string[]
			{
				"CoreUObject",
			}
		);

		bAllowUETypesInNamespaces = true;

		SetupModulePhysicsSupport(Target);
	}
}
