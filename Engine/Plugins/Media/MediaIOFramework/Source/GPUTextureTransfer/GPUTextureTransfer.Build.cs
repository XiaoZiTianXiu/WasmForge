// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

namespace UnrealBuildTool.Rules
{
	public class GPUTextureTransfer : ModuleRules
	{
		public GPUTextureTransfer(ReadOnlyTargetRules Target) : base(Target)
		{
			// no dvp.lib for Arm64
			if (Target.Platform == UnrealTargetPlatform.Win64 && Target.Architecture != UnrealArch.Arm64)
			{
				AddEngineThirdPartyPrivateStaticDependencies(Target, "GPUDirect", "NVAPI");
				PublicDefinitions.Add("DVP_SUPPORTED_PLATFORM=1");

				if (Target.bCompileAgainstEngine)
				{
					AddEngineThirdPartyPrivateStaticDependencies(Target, "Vulkan", "DX11", "DX12");
					PrivateDependencyModuleNames.AddRange(["VulkanRHI", "D3D11RHI", "D3D12RHI"]);
				}
				else
				{
					PublicDefinitions.Add("DVP_SUPPORTED_PLATFORM=0");
				}
			}
			else if (Target.Platform == UnrealTargetPlatform.Linux || Target.Platform == UnrealTargetPlatform.LinuxArm64)
			{
				if (Target.Type != TargetType.Server)
				{
					AddEngineThirdPartyPrivateStaticDependencies(Target, "Vulkan");
					PrivateDependencyModuleNames.Add("VulkanRHI");
				}
				PublicDefinitions.Add("DVP_SUPPORTED_PLATFORM=0");
			}
			else
			{
				PublicDefinitions.Add("DVP_SUPPORTED_PLATFORM=0");
			}

			PublicDependencyModuleNames.AddRange(
            	new string[]
                {
                    "Core",
                    "RHI"
                });

			PrivateDependencyModuleNames.AddRange(
				new string[]
				{
                	"GPUDirect",
					"RenderCore",
				});

			PublicDefinitions.Add("PERF_LOGGING=0");

			if (Target.bBuildEditor)
			{
				PrivateDependencyModuleNames.Add("EditorFramework");
				PrivateDependencyModuleNames.Add("UnrealEd");
			}
		}

	}
}
