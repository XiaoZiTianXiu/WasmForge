// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;

public class NNEModelTests : ModuleRules
{
	public NNEModelTests(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = ModuleRules.PCHUsageMode.UseExplicitOrSharedPCHs;
		
		PublicDependencyModuleNames.AddRange(
			new string[]
			{
                "Core",
                "CoreUObject"
            }
		);
		
		PrivateDependencyModuleNames.AddRange(
			new string[]
			{
                "AssetRegistry",
                "Engine",
                "Json",
                "NNE",
                "RenderCore",
                "RHI"
            }
		);

        PublicDefinitions.Add("NNEMODELTESTS_TENSOR_DATA_ALIGNMENT=64");
        PrivateDefinitions.Add("NNEMODELTESTS_RDG_BUFFER_MULTIPLE=4");
    }
}
