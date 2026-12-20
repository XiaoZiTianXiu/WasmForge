// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "AudioCaptureCore.h"
#include "WasmCaptureBuffer.h"

namespace WasmWebAudioCapture
{
	struct FOpenParams
	{
		FString DeviceId;
		int32 RequestedSampleRate = 0;
		int32 NumChannels = 1;
		bool bEchoCancellation = false;
		bool bNoiseSuppression = false;
		bool bAutomaticGainControl = false;
	};

	FWasmCaptureBuffer& Buffer();

	void WarmDevices();
	bool IsCaptureSupported();
	bool GetInputDevices(TArray<Audio::FCaptureDeviceInfo>& OutDevices);
	int32 GetSampleRate();
	bool IsHardwareFeatureSupported(Audio::EHardwareInputFeature FeatureType);
	void SetHardwareFeatureEnabled(Audio::EHardwareInputFeature FeatureType, bool bEnabled);

	bool OpenStream(const FOpenParams& Params, int32& OutActualSampleRate, int32& OutActualChannels);
	void SetCapturing(bool bCapture);
	void CloseStream();
}
