// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Settings/ChaosVDCoreSettings.h"
#include "ChaosVDPlaybackController.h"
#include "ChaosVDSolverTrackSettings.generated.h"

/**
 * Settings object for Solver Tracks configuration
 */
UCLASS(config=ChaosVD, PerObjectConfig)
class UChaosVDSolverTrackSettings : public UChaosVDSettingsObjectBase
{
	GENERATED_BODY()

public:
	/** Sync mode used to keep all timelines in sync during playback.
	 * Not: Not all solver tracks support all modes. When an unsupported mode is selected, the default mode, RecordedTimestamp, will be used
	 */
	UPROPERTY(config, EditAnywhere, Category="Timeline Sync")
	EChaosVDSyncTimelinesMode SyncMode = EChaosVDSyncTimelinesMode::RecordedTimestamp;
};
