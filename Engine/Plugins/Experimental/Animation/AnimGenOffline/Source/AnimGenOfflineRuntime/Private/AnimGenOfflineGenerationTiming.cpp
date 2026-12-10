// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AnimGenOfflineGenerationTiming.h"

#include "AnimGenOfflineLog.h"
#include "HAL/IConsoleManager.h"
#include "HAL/PlatformTime.h"
#include "HAL/PlatformTLS.h"

namespace UE::AnimGenOffline
{
	static TAutoConsoleVariable<bool> CVarProfileGeneration(
		TEXT("AnimGenOffline.ProfileGeneration"),
		false,
		TEXT("Log generation completion stage wall times, including synchronous animation builds."));

	FAnimGenOfflineGenerationTiming::FAnimGenOfflineGenerationTiming(const TCHAR* InOperation, int32 InNumFrames, int32 InNumBones)
		: Operation(InOperation)
		, NumFrames(InNumFrames)
		, NumBones(InNumBones)
		, bEnabled(CVarProfileGeneration.GetValueOnAnyThread())
	{
		if (bEnabled)
		{
			StartSeconds = FPlatformTime::Seconds();
			StageStartSeconds = StartSeconds;
		}
	}

	FAnimGenOfflineGenerationTiming::~FAnimGenOfflineGenerationTiming()
	{
		RecordStage(TEXT("Finish"));
	}

	void FAnimGenOfflineGenerationTiming::RecordStage(const TCHAR* Stage)
	{
		if (!bEnabled)
		{
			return;
		}

		const double NowSeconds = FPlatformTime::Seconds();
		UE_LOGF(LogAnimGenOffline, Log,
			"GenerationTiming Operation=%ls Stage=%ls Ms=%.3f TotalMs=%.3f Frames=%d Bones=%d Thread=%u",
			Operation, Stage, (NowSeconds - StageStartSeconds) * 1000.0,
			(NowSeconds - StartSeconds) * 1000.0, NumFrames, NumBones, FPlatformTLS::GetCurrentThreadId());
		StageStartSeconds = FPlatformTime::Seconds();
	}
}
