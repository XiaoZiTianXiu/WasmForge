// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "DisplayClusterConfigurationTypes_TimeManagement.h"
#include "Misc/FrameRate.h"

#include "DisplayClusterCustomTimeStep.generated.h"


/**
 * nDisplay custom timestep implementation.
 *
 * Philosophy:
 *
 *   * Advances simulation time by a fixed step at the configured frame rate, never by a measured one: the output runs at
 *     a known rate, and measuring it only adds jitter.
 *   * Every node takes the primary's step, so media and Sequencer advance whole frames in step across the cluster.
 *   * Never waits: the cluster's render sync or media output sync holds the frame rate.
 *   * Corrects drift behind physical time beyond Max Frame Drift in whole frames.
 *
 * Script: frame_rate and max_frame_drift are read/write attributes. The runtime synchronization state and active frame
 * rate (GetSynchronizationState, GetFixedFrameRate) are C++ only.
 */
UCLASS(editinlinenew, DisplayName = "nDisplay TimeStep")
class DISPLAYCLUSTERTIMEMANAGEMENT_API UDisplayClusterCustomTimeStep
	: public UDisplayClusterCustomTimeStepBase
{
	GENERATED_BODY()

public:

	/** Default constructor */
	UDisplayClusterCustomTimeStep();

public:

	//~ Begin UEngineCustomTimeStep
	virtual FString GetDisplayName() const override;
	virtual bool Initialize(class UEngine* InEngine) override;
	virtual void Shutdown(class UEngine* InEngine) override;
	virtual bool UpdateTimeStep(class UEngine* InEngine) override;
	virtual ECustomTimeStepSynchronizationState GetSynchronizationState() const override;
	//~ End UEngineCustomTimeStep

public:

	//~ Begin UFixedFrameRateCustomTimeStep
	virtual FFrameRate GetFixedFrameRate() const override;
	//~ End UFixedFrameRateCustomTimeStep

protected:

	/**
	 * Updates engine time according to the provided frame rate.
	 *
	 * @param InFrameRate Frame rate used to calculate the time step.
	 * @return true if the Engine's TimeStep should also be performed; false otherwise.
	 */
	virtual bool UpdateEngineTime(const FFrameRate& InFrameRate);

public:

	/**
	 * Rate the simulation steps at, one frame per step. Set it to the output's exact rate, such as 24000/1001 for 23.976.
	 * It applies when the time step starts and holds for the session.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Settings")
	FFrameRate FrameRate;

	/** Maximum allowed drift from physical time, expressed in frame periods (frames). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Settings", meta = (ClampMin = "0", ClampMax = "9", UIMin = "0", UIMax = "9"))
	int32 MaxFrameDrift;

private:

	/** Whether we're running nDisplay in cluster operation mode */
	bool bRunningCluster = false;

	/** Current synchronization state */
	ECustomTimeStepSynchronizationState CurrentSyncState = ECustomTimeStepSynchronizationState::Closed;

	/** Frame Rate as applied when the time step started */
	FFrameRate ActiveFrameRate = FFrameRate(24, 1);

	/** Whether the primary has warned that the simulation runs ahead of real time */
	bool bWarnedAheadOfRealTime = false;
};
