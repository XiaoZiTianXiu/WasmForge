// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
// The Vorbis decoder and its libraries stay out of the browser build. Bink stays in
// (BinkAudioDecoder_Wasm.Build.cs): the Wasm cook writes every wave as BINKA by default. Opus stays in too
// (libOpus_Wasm.Build.cs links the web build of libOpus): a wave set to Opus compression cooks as OPUS. RAD Audio stays
// in as well (RadAudioDecoder_Wasm.Build.cs): a wave set to RAD compression cooks as RADA.

using UnrealBuildTool;

public class Engine_Wasm : Engine
{
	public Engine_Wasm(ReadOnlyTargetRules Target) : base(Target)
	{
		DynamicallyLoadedModuleNames.RemoveAll(new System.Collections.Generic.List<string> {
			"VorbisAudioDecoder" }.Contains);
	}
}
