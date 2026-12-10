// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;

public class ChaosClothAssetToolset : ModuleRules
{
	public ChaosClothAssetToolset(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
		IWYUSupport = IWYUSupport.Full;

		PublicDependencyModuleNames.Add("Core");

		PrivateDependencyModuleNames.AddRange(new string[]
		{
			"ChaosClothAssetEditor",          // FLegacyClothingConverter
			"ChaosClothAssetEngine",          // UChaosClothAssetBase, UChaosClothAssetSKMClothingAsset
			"ClothingSystemEditorInterface",  // FClothingSystemEditorInterfaceModule, UClothingAssetFactoryBase, FScopedSkeletalMeshPostEditChange
			"ClothingSystemRuntimeCommon",    // UClothingAssetCommon
			"ClothingSystemRuntimeInterface", // UClothingAssetBase
			"CoreUObject",
			"Engine",
			"SkeletalMeshEditor",
			"ToolsetRegistry",
			"ToolsetRegistryEditor",
			"UnrealEd",                       // FScopedTransaction
		});
	}
}
