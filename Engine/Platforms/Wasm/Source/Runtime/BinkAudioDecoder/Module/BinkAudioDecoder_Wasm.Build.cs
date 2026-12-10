// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
// The Bink Audio decoder for WebAssembly, built from the engine's SDK source by
// Build/BuildThirdParty.py (BinkAudio). Every cooked Wasm wave is BINKA: a wave keeps its own compression type unless the
// format declines the platform, so the [Audio] list in BaseWasmEngine.ini never moved them to ADPCM.

using System.IO;
using UnrealBuildTool;

public class BinkAudioDecoder_Wasm : BinkAudioDecoder
{
	protected override string GetLibrary(ReadOnlyTargetRules Target)
	{
		return Path.Combine(EngineDirectory, "Platforms", "Wasm", "Build", "ThirdParty", "BinkAudio", "wasm64", "libBinkAudio.a");
	}

	public BinkAudioDecoder_Wasm(ReadOnlyTargetRules Target) : base(Target)
	{
	}
}
