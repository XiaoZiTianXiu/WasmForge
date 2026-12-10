// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "PixelStreamingSettings.h"
#include "Settings.h"

FPixelStreamingSimulcastParameters FPixelStreamingSettings::GetSimulcastParameters() 
{
	return UE::PixelStreaming::Settings::SimulcastParameters;
}

bool FPixelStreamingSettings::GetCaptureUseFence() 
{
	return UE::PixelStreaming::Settings::CVarPixelStreamingCaptureUseFence.GetValueOnAnyThread();
}

bool FPixelStreamingSettings::GetVPXUseCompute() 
{
	return UE::PixelStreaming::Settings::CVarPixelStreamingVPXUseCompute.GetValueOnAnyThread();
}