// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

enum class EModularTestPhaseEventType : uint8
{
	RunStarted,
	PhaseStarted,
	Milestone,
	PhaseCompleted,
	RunCompleted
};

enum class EModularTestPhaseOutcome : uint8
{
	Completed,
	Failed,
	TimedOut,
	Cancelled,
	Skipped
};

struct FModularTestPhaseEvent
{
	EModularTestPhaseEventType Type = EModularTestPhaseEventType::PhaseStarted;
	FString PhaseDisplayName;
	FString PluginName;
	FString BucketKey;
	FString SuiteDisplayName;
	FString MilestoneText;
	double DurationSeconds = 0.0;
	EModularTestPhaseOutcome Outcome = EModularTestPhaseOutcome::Completed;
};

// PhaseStarted and PhaseCompleted are not guaranteed to pair: a cancelled flow drops the queued
// completion, and a prerequisite-gated suite reports a completion it never started. Consumers must
// treat RunStarted and RunCompleted as close-all boundaries rather than balancing phases themselves.
DECLARE_MULTICAST_DELEGATE_OneParam(FOnModularTestPhaseEvent, const FModularTestPhaseEvent&);

// Process-stable hub: executors are created per run, so run/phase subscribers bind here, not on the executor.
class FModularTestLiveEvents
{
public:
	static MODULARTESTFRAMEWORK_API FModularTestLiveEvents& Get();
	static MODULARTESTFRAMEWORK_API void Shutdown();

	FOnModularTestPhaseEvent OnPhaseEvent;

	MODULARTESTFRAMEWORK_API void EmitPhaseEvent(const FModularTestPhaseEvent& Event);

	// Stamps the active phase context onto the milestone so suite-layer emitters need no executor knowledge.
	MODULARTESTFRAMEWORK_API void EmitMilestone(const FString& MilestoneText, double DurationSeconds);

private:
	FString ActivePhaseDisplayName;
	FString ActivePluginName;
	FString ActiveBucketKey;
	FString ActiveSuiteDisplayName;

	static TUniquePtr<FModularTestLiveEvents> Instance;
};
