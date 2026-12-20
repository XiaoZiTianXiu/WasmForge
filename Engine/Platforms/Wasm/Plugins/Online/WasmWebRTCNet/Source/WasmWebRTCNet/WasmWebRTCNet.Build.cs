// Copyright Epic Games, Inc. All Rights Reserved.

using System.IO;
using UnrealBuildTool;

public class WasmWebRTCNet : ModuleRules
{
	public WasmWebRTCNet(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;

		PublicDependencyModuleNames.AddRange(new string[]
		{
			"Core",
			"CoreUObject",
			"Engine",
			"Sockets",
			"NetCore",
			"OnlineSubsystemUtils"
		});

		PrivateDependencyModuleNames.AddRange(new string[]
		{
			"Json",
			"WebSockets"
		});

		if (Target.Platform == UnrealTargetPlatform.Wasm)
		{
			PublicAdditionalLibraries.Add(Path.Combine(ModuleDirectory, "Private/Bridge/library_wasm_webrtc_net.js"));
		}
	}
}
