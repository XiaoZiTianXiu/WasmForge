// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;

public class PhysicsToolsets : ModuleRules
{
	public PhysicsToolsets(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = ModuleRules.PCHUsageMode.UseExplicitOrSharedPCHs;
		IWYUSupport = IWYUSupport.Full;
		bUseUnity = true;

		PublicDependencyModuleNames.AddRange(
			new string[]
			{
				"Core",
			}
		);

		PrivateDependencyModuleNames.AddRange(
			new string[]
			{
				"CoreUObject",
				"EditorScriptingUtilities",
				"Engine",
				// the toolset forwards everything to UPhysicsAssetEditorSubsystem in here
				"PhysicsAssetEditor",
				"PhysicsUtilities",
				"ToolsetRegistry",
				"ToolsetRegistryEditor",
				"UnrealEd",
			}
		);
	}
}
