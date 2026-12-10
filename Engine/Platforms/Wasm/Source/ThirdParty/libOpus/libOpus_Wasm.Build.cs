// Copyright Epic Games, Inc. All Rights Reserved.
// UE 5.9: libOpus 1.1 (the engine's source, BuildForUE/opus/CMakeLists.txt's float source list), built by
// Engine/Platforms/Wasm/Build/BuildThirdParty.py libOpus. Voice (OnlineSubsystemUtils, a default plugin) links it, so a
// content-only project with the default plugins links for Wasm. The speex resampler is not built: nothing on Wasm uses it.

using System.IO;
using UnrealBuildTool;

public class libOpus_Wasm : libOpus
{
	public libOpus_Wasm(ReadOnlyTargetRules Target) : base(Target)
	{
		PublicAdditionalLibraries.Add(Path.Combine(EngineDirectory, "Platforms", "Wasm", "Build", "ThirdParty", "libOpus", "wasm64", "liblibOpus.a"));
	}
}
