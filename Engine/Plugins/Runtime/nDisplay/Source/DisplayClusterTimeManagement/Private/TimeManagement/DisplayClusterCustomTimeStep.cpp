// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "TimeManagement/DisplayClusterCustomTimeStep.h"

#include "Cluster/IDisplayClusterClusterManager.h"
#include "Engine/Engine.h"
#include "HAL/PlatformTime.h"
#include "Misc/App.h"

#include "DisplayClusterEnums.h"
#include "DisplayClusterTimeManagementLog.h"
#include "IDisplayCluster.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(DisplayClusterCustomTimeStep)


namespace UE::nDisplay::TimeManagement::Private
{
	/** Rate used when the configured one can't step: a zero numerator would make the frame period infinite. */
	static const FFrameRate DefaultFrameRate(24, 1);

	static bool IsUsableFrameRate(const FFrameRate& InFrameRate)
	{
		return InFrameRate.IsValid() && InFrameRate.Numerator > 0;
	}

	static FFrameRate GetSteppableFrameRate(const FFrameRate& InFrameRate)
	{
		return IsUsableFrameRate(InFrameRate) ? InFrameRate : DefaultFrameRate;
	}

	/** How far ahead of real time the simulation must run before no render pipeline's queued frames explain it. */
	static constexpr double AheadOfRealTimeWarningSeconds = 1.0;
}


UDisplayClusterCustomTimeStep::UDisplayClusterCustomTimeStep()
	: FrameRate(UE::nDisplay::TimeManagement::Private::DefaultFrameRate)
	, MaxFrameDrift(1)
{
}

FString UDisplayClusterCustomTimeStep::GetDisplayName() const
{
	return GetName();
}

bool UDisplayClusterCustomTimeStep::Initialize(class UEngine* InEngine)
{
	bRunningCluster  = false;
	CurrentSyncState = ECustomTimeStepSynchronizationState::Error;

	// Some safety
	if (!IsValid(InEngine) || !IDisplayCluster::IsAvailable())
	{
		UE_LOGF(LogDisplayClusterTimeManagement, Warning, "DCCustomTimeStep: Couldn't initialize - invalid engine or DisplayCluster module unavailable");
		return false;
	}

	// Make sure we're in cluster mode
	bRunningCluster = (IDisplayCluster::Get().GetOperationMode() == EDisplayClusterOperationMode::Cluster);
	if (!bRunningCluster)
	{
		UE_LOGF(LogDisplayClusterTimeManagement, Warning, "DCCustomTimeStep: Couldn't initialize - invalid operation mode");
		return false;
	}

	bWarnedAheadOfRealTime = false;

	if (!UE::nDisplay::TimeManagement::Private::IsUsableFrameRate(FrameRate))
	{
		UE_LOGF(LogDisplayClusterTimeManagement, Warning, "DCCustomTimeStep: Frame Rate [%d/%d] can't step the simulation, so it steps at [%d/%d]",
			FrameRate.Numerator, FrameRate.Denominator,
			UE::nDisplay::TimeManagement::Private::DefaultFrameRate.Numerator, UE::nDisplay::TimeManagement::Private::DefaultFrameRate.Denominator);
	}

	// The rate holds for the whole session: systems such as timecode synchronization read it once
	ActiveFrameRate  = UE::nDisplay::TimeManagement::Private::GetSteppableFrameRate(FrameRate);
	CurrentSyncState = ECustomTimeStepSynchronizationState::Synchronized;

	UE_LOGF(LogDisplayClusterTimeManagement, Log, "DCCustomTimeStep: Stepping at [%d/%d], MaxFrameDrift=%d",
		ActiveFrameRate.Numerator, ActiveFrameRate.Denominator, MaxFrameDrift);

	return true;
}

void UDisplayClusterCustomTimeStep::Shutdown(class UEngine* InEngine)
{
	bRunningCluster  = false;
	CurrentSyncState = ECustomTimeStepSynchronizationState::Closed;
}

bool UDisplayClusterCustomTimeStep::UpdateTimeStep(class UEngine* InEngine)
{
	// If not cluster mode, then let the engine manage the time step
	if (!bRunningCluster)
	{
		return true;
	}

	// Secondary nodes take the time data the primary exports
	const IDisplayClusterClusterManager* const ClusterMgr = IDisplayCluster::Get().GetClusterMgr();
	if (!ClusterMgr || !ClusterMgr->IsPrimary())
	{
		return true;
	}

	// Update and return false, so the engine won't calculate on its own
	return UpdateEngineTime(ActiveFrameRate);
}

ECustomTimeStepSynchronizationState UDisplayClusterCustomTimeStep::GetSynchronizationState() const
{
	return CurrentSyncState;
}

FFrameRate UDisplayClusterCustomTimeStep::GetFixedFrameRate() const
{
	return CurrentSyncState == ECustomTimeStepSynchronizationState::Synchronized
		? ActiveFrameRate
		: UE::nDisplay::TimeManagement::Private::GetSteppableFrameRate(FrameRate);
}

bool UDisplayClusterCustomTimeStep::UpdateEngineTime(const FFrameRate& InFrameRate)
{
	if (!UE::nDisplay::TimeManagement::Private::IsUsableFrameRate(InFrameRate))
	{
		return true;
	}

	// Move "CurrentTime" from the previous frame to "LastTime" of the current one
	UpdateApplicationLastTime();

	// This is our "LastTime" of the current frame
	const double LastTime = FApp::GetLastTime();

	// The real (platform) time
	const double CurrentTime = FPlatformTime::Seconds();

	// Fixed frame duration based on the configured frame rate
	const double TargetPeriod = InFrameRate.AsInterval();

	// Next simulation time if no catch up required. It might be changed while catching up.
	double DesiredNextTime = LastTime + TargetPeriod;

	// Difference between real time and simulation time.
	// * Positive - the simulation is running behind and needs to catch up.
	// * Negative - the simulation is running ahead of real time.
	const double DriftTime = CurrentTime - DesiredNextTime;

	// Absolute time drift to compare with the threshold
	const double DriftTimeAbs = FMath::Abs(DriftTime);

	// The time drift expressed in complete frames
	const int32 DriftFrames = FMath::FloorToInt(DriftTimeAbs / TargetPeriod);

	// Delta time to use on this frame. By default, it uses our fixed time step. However, it might
	// be changed if we need to catch up.
	double DeltaTime = TargetPeriod;

	if (DriftTime < 0)
	{
		// The cluster's output or media sync holds the rate, so this never waits. The game thread runs ahead of
		// presentation by the frames the render pipeline queues; a second ahead means nothing holds the cluster to this
		// rate, or the output runs faster than it.
		if (!bWarnedAheadOfRealTime && DriftTimeAbs > UE::nDisplay::TimeManagement::Private::AheadOfRealTimeWarningSeconds)
		{
			bWarnedAheadOfRealTime = true;
			UE_LOGF(LogDisplayClusterTimeManagement, Warning, "DCCustomTimeStep: The simulation runs %d frames ahead of real time at [%d/%d]. Nothing holds the cluster to that rate, or its output runs faster: set Frame Rate to the output's rate.",
				DriftFrames, InFrameRate.Numerator, InFrameRate.Denominator);
		}
	}
	// If underperforming, see if it's time to catch up with real time
	else if (DriftFrames > MaxFrameDrift)
	{
		// Step over the drifted frames as well as the current one, so the simulation ends up less than one frame behind real time.
		DeltaTime = (DriftFrames + 1) * TargetPeriod;
		// Also, recalculate the simulation time according to the new delta
		DesiredNextTime = LastTime + DeltaTime;

		UE_LOGF(LogDisplayClusterTimeManagement, Warning, "DCCustomTimeStep: Catching up from behind (%d frames) - DriftTime=%f, DeltaTime=%f",
			DriftFrames, DriftTime, DeltaTime);
	}

	UE_LOGF(LogDisplayClusterTimeManagement, VeryVerbose, "DCCustomTimeStep: LastTime=%f, NewCurTime=%f, DeltaTime=%f, PlatformTime=%f",
		LastTime, DesiredNextTime, DeltaTime, FPlatformTime::Seconds());

	// Update engine time according to our calculations
	FApp::SetCurrentTime(DesiredNextTime);
	FApp::SetDeltaTime(DeltaTime);
	FApp::SetIdleTime(0.0);
	FApp::SetIdleTimeOvershoot(0.0);

	// Returns false so the Engine won't have to perform TimeStep on its side.
	return false;
}
