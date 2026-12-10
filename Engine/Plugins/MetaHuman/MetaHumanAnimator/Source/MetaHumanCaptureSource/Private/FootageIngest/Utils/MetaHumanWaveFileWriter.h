// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

class IMetaHumanWaveFileWriter
{
public:
	virtual bool Open(const FString& WavFilename, int32 SampleRate, int32 NumChannels, int32 BitsPerSample) = 0;
	virtual bool Append(class IMediaAudioSample* Sample) = 0;
	virtual bool Close() = 0;

	virtual ~IMetaHumanWaveFileWriter() = default;

	static TSharedPtr<IMetaHumanWaveFileWriter> Create();
};
