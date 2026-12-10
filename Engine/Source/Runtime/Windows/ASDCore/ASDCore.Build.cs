// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;

[SupportedPlatformGroups("Windows")]
public class ASDCore : ModuleRules
{
	public ASDCore(ReadOnlyTargetRules Target) : base(Target)
	{
		// Shared module for D3D12 Advanced Shader Delivery (ASD) code used by both the ASDTool
		// standalone program and the editor/runtime. Keep dependencies to a minimum and avoid any
		// Engine-only dependency so ASDTool (a UE Program target with bCompileAgainstEngine=false)
		// can link this module cleanly.

		PublicDependencyModuleNames.AddRange(new string[] {
			"Core",
		});

		PrivateDependencyModuleNames.AddRange(new string[] {
			"Json",
		});

		// Pulls AgilitySDK + d3d12.lib + dxgi.lib + dxguid.lib via the central DX12 wrapper.
		AddEngineThirdPartyPrivateStaticDependencies(Target, "DX12");
	}
}
