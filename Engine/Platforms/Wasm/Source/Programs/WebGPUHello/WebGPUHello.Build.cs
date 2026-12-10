// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;

public class WebGPUHello : ModuleRules
{
	public WebGPUHello(ReadOnlyTargetRules Target) : base(Target)
	{
		PublicIncludePathModuleNames.Add("Launch");
		PrivateDependencyModuleNames.AddRange(new string[] { "Core", "CoreUObject", "ApplicationCore", "Projects", "RHI", "RenderCore", "WebGPURHI", "WebGPU" });
		// T15 calls the WebGPU bindings on the RHI's executor (the RHI's private header)
		PrivateIncludePaths.Add(System.IO.Path.Join(ModuleDirectory, "..", "..", "Runtime", "WebGPURHI", "Private"));
	}
}
