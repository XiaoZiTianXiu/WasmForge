// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "AVConfig.h"
#include "Audio/AudioPacket.h"

#include "SimpleAV.h"

#include "SimpleAudio.generated.h"

#define UE_API AVCODECSCORERHI_API

UENUM(BlueprintType)
enum class ESimpleAudioCodec : uint8
{
	AAC = 0,
};

USTRUCT(BlueprintType)
struct FSimpleAudioPacket
{
	GENERATED_BODY()

public:
	FAudioPacket RawPacket;
};

UCLASS(MinimalAPI, Abstract)
class USimpleAudioHelper : public USimpleAVHelper
{
	GENERATED_BODY()

public:
	static UE_API ESimpleAudioCodec GuessCodec(TSharedRef<FAVInstance> const& Instance);
};

#undef UE_API
