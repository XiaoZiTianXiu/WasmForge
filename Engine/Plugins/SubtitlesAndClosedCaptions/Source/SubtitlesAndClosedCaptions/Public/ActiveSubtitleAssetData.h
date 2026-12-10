// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once 

struct FSubtitleAssetData;

#include "Engine/TimerHandle.h"
#include "Subtitles/SubtitlesAndClosedCaptionsTypes.h"
#include "UObject/ObjectPtr.h"

#include "ActiveSubtitleAssetData.generated.h"

USTRUCT()
struct FActiveSubtitleAssetData
{
	GENERATED_BODY()

	UPROPERTY()
	FSubtitleAssetData Subtitle;

	FTimerHandle DurationTimerHandle;
};
