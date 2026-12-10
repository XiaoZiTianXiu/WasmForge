// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
// The RAD Audio decoder for WebAssembly, built from the engine's RAD Audio SDK source by Build/BuildThirdParty.py (RadAudio)
// into the SDK's Lib folder beside the other platforms' libraries. Without it the module defines WITH_RAD_AUDIO=0 and a
// wave set to RAD compression (cooked as RADA) has no decoder.

using System.IO;
using UnrealBuildTool;

public class RadAudioDecoder_Wasm : RadAudioDecoder
{
	protected override string[] GetRadAudioPlatformString(ReadOnlyTargetRules Target, out bool bIsWindowsLib)
	{
		bIsWindowsLib = false;
		return new string[] { "wasm64" };
	}

	public RadAudioDecoder_Wasm(ReadOnlyTargetRules Target) : base(Target)
	{
		// The base looks for the library next to this subclass (the platform folder); the web library lives with the others
		PublicAdditionalLibraries.Clear();
		PublicAdditionalLibraries.Add(Path.Combine(ModuleDirectory, "..", "SDK", "Lib", "libradaudio_decoder_wasm64.a"));
	}
}
