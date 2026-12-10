// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using System.IO;

namespace UnrealBuildTool.Rules
{
	public class SharedMemoryMedia : ModuleRules
	{
		public SharedMemoryMedia(ReadOnlyTargetRules Target) : base(Target)
		{
			PublicDependencyModuleNames.AddRange(
				new string[] {
					"MediaIOCore",
				});

			PrivateDependencyModuleNames.AddRange(
				new string[] {
					"Core",
					"CoreUObject",
					"Engine",
					"Media",
					"MediaAssets",
					"RenderCore",
					"Renderer",
					"RHI",
				});

			if (Target.Platform.IsInGroup(UnrealPlatformGroup.Windows))
			{
				AddEngineThirdPartyPrivateStaticDependencies(Target, "DX12");
				PrivateDependencyModuleNames.Add("D3D12RHI");
			}

			// The Vulkan platform (Private/Platforms/Vulkan) compiles only where its headers are available.
			bool bWithVulkan = Target.Platform.IsInGroup(UnrealPlatformGroup.Windows) || Target.Platform.IsInGroup(UnrealPlatformGroup.Linux);
			if (bWithVulkan)
			{
				// Only IVulkanDynamicRHI is used, through GDynamicRHI, so the module is not linked.
				AddEngineThirdPartyPrivateStaticDependencies(Target, "Vulkan");
				PrivateIncludePathModuleNames.Add("VulkanRHI");
			}
			PrivateDefinitions.Add("WITH_SHARED_MEMORY_MEDIA_VULKAN=" + (bWithVulkan ? "1" : "0"));

			// The Metal platform (Private/Platforms/Mac)
			if (Target.Platform == UnrealTargetPlatform.Mac)
			{
				bRequiresPlatformSDK = true;

				// Only IMetalDynamicRHI is used, through GDynamicRHI, so the module is not linked.
				AddEngineThirdPartyPrivateStaticDependencies(Target, "MetalCPP");
				PrivateIncludePathModuleNames.Add("MetalRHI");

				PublicFrameworks.AddRange(
					new string[] {
						"CoreVideo",
						"IOSurface",
					});
			}
		}
	}
}
