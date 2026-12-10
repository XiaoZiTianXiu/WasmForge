// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

namespace UnrealBuildTool.Rules
{
	public class AudioCapture_VisionOS : AudioCapture
	{
		public AudioCapture_VisionOS(ReadOnlyTargetRules Target) : base(Target)
		{
			if (Target.Platform == UnrealTargetPlatform.VisionOS)
            {
                PrivateDependencyModuleNames.Add("AudioCaptureAudioUnit");
            }
        }
	}
}