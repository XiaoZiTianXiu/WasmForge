// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "IOSReplayKitControl.h"
#include "IOSReplayKit.h"

void UIOSReplayKitControl::StartRecording(bool bMicrophoneEnabled)
{
    IIOSReplayKitModuleInterface::Get().Initialize(bMicrophoneEnabled, false);
    IIOSReplayKitModuleInterface::Get().StartRecording();
	
    UE_LOGF(LogIOSReplayKit, Log, "Starting recording!");
}

void UIOSReplayKitControl::StopRecording()
{
    IIOSReplayKitModuleInterface::Get().StopRecording();
    UE_LOGF(LogIOSReplayKit, Log, "Stopping recording!");
}

void UIOSReplayKitControl::StartCaptureToFile(bool bMicrophoneEnabled)
{
    IIOSReplayKitModuleInterface::Get().Initialize(bMicrophoneEnabled, false);
    IIOSReplayKitModuleInterface::Get().StartCaptureToFile();
}

void UIOSReplayKitControl::StopCapture()
{
    IIOSReplayKitModuleInterface::Get().StopCapture();
}
