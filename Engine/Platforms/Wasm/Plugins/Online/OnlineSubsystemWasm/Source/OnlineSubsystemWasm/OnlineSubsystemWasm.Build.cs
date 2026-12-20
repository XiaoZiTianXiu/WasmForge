// Copyright Epic Games, Inc. All Rights Reserved.

using System.IO;
using UnrealBuildTool;

public class OnlineSubsystemWasm : ModuleRules
{
	public OnlineSubsystemWasm(ReadOnlyTargetRules Target) : base(Target)
	{
		PrivateDefinitions.Add("ONLINESUBSYSTEMWASM_PACKAGE=1");
		PCHUsage = ModuleRules.PCHUsageMode.UseExplicitOrSharedPCHs;

		PublicDependencyModuleNames.AddRange(
			new string[]
			{
				"OnlineSubsystem"
			}
		);

		PrivateDependencyModuleNames.AddRange(
			new string[]
			{
				"Core",
				"CoreUObject",
				"Engine",
				"HTTP",
				"WebSockets",
				"Json",
				"JsonUtilities",
				"Sockets",
				"OnlineBase",
				"OnlineSubsystemUtils"
			}
		);

		if (Target.Platform == UnrealTargetPlatform.Wasm)
		{
			PublicAdditionalLibraries.Add(Path.Combine(ModuleDirectory, "Private/Bridge/library_wasm_auth.js"));
		}
	}
}
