// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Templates/SharedPointer.h"

class FWebMMediaAudioSample;
class FWebMMediaTextureSample;

class IWebMSamplesSink
{
public:
	virtual void AddVideoSampleFromDecodingThread(TSharedRef<FWebMMediaTextureSample, ESPMode::ThreadSafe> Sample) = 0;
	virtual void AddAudioSampleFromDecodingThread(TSharedRef<FWebMMediaAudioSample, ESPMode::ThreadSafe> Sample) = 0;
	virtual void ReportVideoDecodingError(FString InErrorMessage) = 0;
	virtual void ReportAudioDecodingError(FString InErrorMessage) = 0;

	virtual ~IWebMSamplesSink() {}
};
