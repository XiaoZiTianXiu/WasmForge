// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;
using System.IO;

public class AudioCaptureWasm : ModuleRules
{
	public AudioCaptureWasm(ReadOnlyTargetRules Target) : base(Target)
	{
		PrivateDependencyModuleNames.AddRange(new string[]
		{
			"Core",
			"AudioCaptureCore",
			"AudioMixerWebAudio"
		});

		PublicDefinitions.Add("WITH_AUDIOCAPTURE=1");
		PublicAdditionalLibraries.Add(Path.Combine(ModuleDirectory, "Private/Bridge/library_wasm_audiocapture.js"));
	}
}
