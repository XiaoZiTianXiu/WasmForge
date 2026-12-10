// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include <CoreMinimal.h>
#include <Misc/Timespan.h>
#include <Templates/SharedPointer.h>

#include "MediaDecoderOutput.h"

class ISubtitleDecoderOutput
{
public:
	virtual ~ISubtitleDecoderOutput() = default;

	virtual const TArray<uint8>& GetData() = 0;
	virtual FDecoderTimeStamp GetTime() const = 0;
	virtual FTimespan GetDuration() const = 0;

	virtual const FString& GetFormat() const = 0;
	virtual const FString& GetID() const = 0;

	virtual void SetTime(FDecoderTimeStamp& InTime) = 0;
};

using ISubtitleDecoderOutputPtr = TSharedPtr<ISubtitleDecoderOutput, ESPMode::ThreadSafe>;
