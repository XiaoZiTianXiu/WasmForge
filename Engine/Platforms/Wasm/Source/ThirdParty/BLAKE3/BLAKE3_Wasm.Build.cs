// Copyright Epic Games, Inc. All Rights Reserved.
// BLAKE3 1.3.1, portable C only, built by Engine/Platforms/Wasm/Build/BuildThirdParty.py.

using System.IO;
using UnrealBuildTool;

public class BLAKE3_Wasm : BLAKE3
{
	public BLAKE3_Wasm(ReadOnlyTargetRules Target) : base(Target)
	{
		PublicAdditionalLibraries.Add(Path.Combine(EngineDirectory, "Platforms", "Wasm", "Build", "ThirdParty", "BLAKE3", "wasm64", "libBLAKE3.a"));
	}
}
