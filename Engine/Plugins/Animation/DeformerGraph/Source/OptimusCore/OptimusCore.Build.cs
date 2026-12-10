// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using System.IO;
namespace UnrealBuildTool.Rules
{
    public class OptimusCore : ModuleRules
    {
        public OptimusCore(ReadOnlyTargetRules Target) : base(Target)
		{
			NumIncludedBytesPerUnityCPPOverride = 688128; // best unity size found from using UBT ProfileUnitySizes mode

			PrivateIncludePaths.Add(Path.Combine(EngineDirectory, "Source/Runtime/Renderer/Private"));

            PublicDependencyModuleNames.AddRange(
				new string[]
				{
					"SlateCore"
				}
			);

            PrivateDependencyModuleNames.AddRange(
                new string[]
                {
					"ComputeFramework",
					"Core",
					"CoreUObject",
					"Engine",
					"OptimusSettings",
					"Projects",
					"RenderCore",
					"Renderer",
					"RHI",
					"RigVM",
					"ControlRig",
					"StaticMeshDescription",
					"MeshDescription"
				}
			);

            if (Target.bBuildEditor == true)
            {
	            PrivateDependencyModuleNames.AddRange(
		            new string[]
		            {
			            "RigVMDeveloper",
		            }
	            );
            }
        }
    }
}
