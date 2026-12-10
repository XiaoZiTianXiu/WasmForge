// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;

public class PBIK : ModuleRules
{
	public PBIK(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = ModuleRules.PCHUsageMode.UseExplicitOrSharedPCHs;

		PublicDependencyModuleNames.AddRange(
			new string[]
			{
				"Core",
				"RigVM",
				"ControlRig",
			}
			);

		PrivateDependencyModuleNames.AddRange(
			new string[]
			{
				"CoreUObject",
			}
			);

		if (Target.bBuildEditor == true)
		{
			PublicDependencyModuleNames.Add("ControlRigDeveloper");
			PublicDependencyModuleNames.Add("ControlRigEditor");

			PrivateDependencyModuleNames.Add("Engine");
			PrivateDependencyModuleNames.Add("AssetTools");
			PrivateDependencyModuleNames.Add("UnrealEd");
			PrivateDependencyModuleNames.Add("RigVMDeveloper");
			PrivateDependencyModuleNames.Add("RigVMEditor");
		}
	}
}
