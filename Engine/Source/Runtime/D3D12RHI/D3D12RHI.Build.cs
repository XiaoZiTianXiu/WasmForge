// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using EpicGames.Core;
using UnrealBuildTool;

[SupportedPlatformGroups("Microsoft")]
public class D3D12RHI : ModuleRules
{
	public D3D12RHI(ReadOnlyTargetRules Target) : base(Target)
	{
		PrivateIncludePathModuleNames.AddAll(
			"Shaders"
		);

		PrivateDependencyModuleNames.AddAll(
			"CoreUObject",
			"RHICore",
			"RenderCore",
			"TraceLog"
		);

		if (Target.bCompileAgainstEngine)
		{
			PrivateDependencyModuleNames.Add("Engine");
		}

		PublicIncludePathModuleNames.AddAll(
			"DX12"
		);

		PublicDependencyModuleNames.AddAll(
			"Core",
			"RHI"
		);

		AddEngineThirdPartyPrivateStaticDependencies(Target, "AMD_AGS");
		AddEngineThirdPartyPrivateStaticDependencies(Target, "DX12");
		AddEngineThirdPartyPrivateStaticDependencies(Target, "IntelExtensionsFramework");
		AddEngineThirdPartyPrivateStaticDependencies(Target, "NVAftermath");
		AddEngineThirdPartyPrivateStaticDependencies(Target, "NVAPI");

		if (Target.Platform.IsInGroup(UnrealPlatformGroup.Windows))
		{
			PublicDependencyModuleNames.Add("WindowsD3D");
			if (Target.bCompileAgainstEngine)
			{
				PrivateDependencyModuleNames.Add("HeadMountedDisplay");
			}

			PublicDefinitions.Add("D3D12RHI_PLATFORM_HAS_CUSTOM_INTERFACE=0");

			PrivateDependencyModuleNames.Add("ASDCore");
			PublicDefinitions.Add("D3D12RHI_USE_ASD=1");

			if (Target.WindowsPlatform.bPixProfilingEnabled &&
				(Target.Configuration != UnrealTargetConfiguration.Shipping || Target.bAllowProfileGPUInShipping) &&
				(Target.Configuration != UnrealTargetConfiguration.Test || Target.bAllowProfileGPUInTest))
			{
				PublicDefinitions.Add("PROFILE");
				PublicDependencyModuleNames.Add("WinPixEventRuntime");
			}
		}
	}
}
