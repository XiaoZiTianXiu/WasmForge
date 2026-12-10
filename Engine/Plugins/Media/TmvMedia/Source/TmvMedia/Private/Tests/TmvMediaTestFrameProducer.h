// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Transcoder/TmvMediaFrameProducer.h"

#include "TmvMediaTestFrameProducer.generated.h"

/**
 * Frame producer stub used only by the TmvMedia tests, which simulates frames still in flight: while bFramesInFlight is
 * set, a stop request leaves it Stopping, like a producer waiting for frames that are still being encoded.
 */
UCLASS()
class UTmvMediaTestFrameProducer : public UTmvMediaFrameProducer
{
	GENERATED_BODY()

public:
	/** While true, the producer stays Stopping when asked to stop. */
	bool bFramesInFlight = false;

	//~ Begin UTmvMediaTranscodeStage
	virtual void RequestStop(UTmvMediaTranscodeJob* InParentJob) override
	{
		if (bFramesInFlight)
		{
			SetStageStatus(ETmvMediaTranscodeStageStatus::Stopping, InParentJob);
			return;
		}
		Super::RequestStop(InParentJob);
	}

	virtual void Tick(UTmvMediaTranscodeJob* InParentJob, const FTmvMediaTranscodeJobTime& InTime) override
	{
		Super::Tick(InParentJob, InTime);
		if (!bFramesInFlight && GetStageStatus() == ETmvMediaTranscodeStageStatus::Stopping)
		{
			Super::RequestStop(InParentJob);
		}
	}
	//~ End UTmvMediaTranscodeStage
};
