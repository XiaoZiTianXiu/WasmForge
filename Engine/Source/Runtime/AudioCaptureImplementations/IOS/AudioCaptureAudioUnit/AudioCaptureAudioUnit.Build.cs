// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;

public class AudioCaptureAudioUnit : ModuleRules
{
    public AudioCaptureAudioUnit(ReadOnlyTargetRules Target) : base(Target)
    {
	    bRequiresPlatformSDK = true;
        PublicFrameworks.AddRange(new string[] { "CoreAudio", "AVFoundation", "AudioToolbox" });
        PrivateDependencyModuleNames.Add("Core");
        PrivateDependencyModuleNames.Add("AudioCaptureCore");
        PublicDefinitions.Add("WITH_AUDIOCAPTURE=1");
    }
}
