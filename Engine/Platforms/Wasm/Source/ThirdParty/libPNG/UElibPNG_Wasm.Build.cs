// Copyright Epic Games, Inc. All Rights Reserved.
// libPNG 1.6.44 (the engine's source), built by
// Engine/Platforms/Wasm/Build/BuildThirdParty.py libPNG.

using System.IO;
using UnrealBuildTool;

public class UElibPNG_Wasm : UElibPNG
{
	public UElibPNG_Wasm(ReadOnlyTargetRules Target) : base(Target)
	{
		PublicAdditionalLibraries.Add(Path.Combine(EngineDirectory, "Platforms", "Wasm", "Build", "ThirdParty", "libPNG", "wasm64", "liblibPNG.a"));
	}
}
