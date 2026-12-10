// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "Delegates/IDelegateInstance.h"
#include "IO/IoStoreOnDemand.h"
#include "Templates/UniquePtr.h"

class UCanvas;
class APlayerController;

namespace UE::IoStore
{

class FPersistentCVarSettings;

class FIoStoreOnDemandHudPanel
{
public:
	FIoStoreOnDemandHudPanel();
	~FIoStoreOnDemandHudPanel();

private:
	/** Draws the HUD into the supplied debug canvas. Shared by every registered debug draw callback. */
	void OnDraw(UCanvas* Canvas);

	/** UDebugDrawService callback. Invoked during the viewport draw, when the debug canvas is valid. */
	void OnDebugDraw(UCanvas* Canvas, APlayerController* PlayerController);

	/** This frame's data rate values produced by UpdateThroughputHistory: live readings for the numeric label plus the derived scale and scroll phase for the graph. */
	struct FThroughputReadout
	{
		/** Newest live throughput sample, KiB/s. Shown in the numeric label. */
		uint32 CurrentThroughputKiBps = 0;

		/** Current rate limit cap, KiB/s. Shown in the numeric label. A non-positive value means uncapped. */
		int32 CurrentCapKiBps = 0;

		/** Retained-history peak rounded up to a "nice" Y-axis maximum. */
		uint32 NicePeak = 0;

		/** Slot capacity the graph is laid out for (iax.HudDataRateSampleCount). */
		int32 MaxSamples = 0;
	};

	/** Samples the HTTP throughput, advances the once-per-second history ring buffer, and returns this frame's readout. */
	FThroughputReadout UpdateThroughputHistory(double Now);

	FDelegateHandle DebugDrawDelegateHandle;

	/** Persists the hud's customization cvars across sessions and provides the iax.HudResetToDefault command. */
	TUniquePtr<FPersistentCVarSettings> HudSettings;

	/**
	 * Stabilized throughput samples, newest first. Once per second the value that has settled out of the newest API
	 * slot is pushed onto the front. The buffer is capped at iax.HudDataRateSampleCount; when full, the oldest
	 * sample is dropped off the back.
	 */
	TArray<uint32> ThroughputHistory;

	/** HTTP rate limit cap recorded for each entry in ThroughputHistory, kept in lockstep. A non-positive value means uncapped. */
	TArray<int32> RateLimitHistory;

	double LastThroughputPollTime = 0.0;
};

} // namespace UE::IoStore
