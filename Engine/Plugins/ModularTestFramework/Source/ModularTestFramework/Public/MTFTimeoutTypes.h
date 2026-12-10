// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "MTFTimeoutTypes.generated.h"

namespace UE::MTF
{
	// True when -MTF.NoTimeouts is set; a set runtime override beats it.
	MODULARTESTFRAMEWORK_API bool AreTimeoutsSuppressed();

	// Game-thread-only runtime override; a set value beats the cmdline flag, unset restores it.
	MODULARTESTFRAMEWORK_API void SetTimeoutsSuppressedOverride(TOptional<bool> Override);

	// The raw override state, for callers that save and restore around their own set.
	MODULARTESTFRAMEWORK_API TOptional<bool> GetTimeoutsSuppressedOverride();

	// Effective scale = max(cmdline -MTF.TimeoutScale=N, UMTFTimeoutSettings::Scale, debugger-attached DebuggerScale); a set runtime override beats the max.
	MODULARTESTFRAMEWORK_API double GetEffectiveTimeoutScale();

	// Game-thread-only runtime override; a set value beats the cmdline/settings max, unset restores it. A value <= 0.0 ensures and keeps the prior override.
	MODULARTESTFRAMEWORK_API void SetTimeoutScaleOverride(TOptional<double> Override);

	// The raw override state, for callers that save and restore around their own set.
	MODULARTESTFRAMEWORK_API TOptional<double> GetTimeoutScaleOverride();

	// The one encoding of a spawned worker's timeout args; the claim identity folds this same string, so equal identity means equal emitted args.
	MODULARTESTFRAMEWORK_API FString BuildWorkerTimeoutArgs();

	// Spawned workers freeze the emitted timeout args, so the claim identity folds in the args a worker spawned now would receive; the default state (no suppression, scale 1.0) returns the guid untouched.
	MODULARTESTFRAMEWORK_API FGuid FoldTimeoutStateIntoConfigGuid(const FGuid& SuiteConfigGuid);
}

USTRUCT(BlueprintType, meta = (MinimalAPI))
struct FMTFTimeoutFailure
{
	GENERATED_BODY()

	// One of: "TickUntil", "OpDispatch", "Handshake", "WorkerSilent".
	UPROPERTY(BlueprintReadOnly, Category = "Modular Test")
	FName Stage;

	// FStringView contents copied at failure time; lifetime is independent of the caller.
	UPROPERTY(BlueprintReadOnly, Category = "Modular Test")
	FString WaitLabel;

	UPROPERTY(BlueprintReadOnly, Category = "Modular Test")
	double ElapsedSeconds = 0.0;

	UPROPERTY(BlueprintReadOnly, Category = "Modular Test")
	double EffectiveBudget = 0.0;

	UPROPERTY(BlueprintReadOnly, Category = "Modular Test")
	FString InFlightContext;

	// "TestTotal" if the outer per-test deadline ran out first, else == Stage.
	UPROPERTY(BlueprintReadOnly, Category = "Modular Test")
	FName StageThatExhaustedBudget;

	bool IsValid() const;
};

struct FMTFDeadline
{
	// FPlatformTime::Seconds() target; -1.0 means unstamped (Remaining returns FTimespan::MaxValue worth of seconds).
	double DeadlineWallClock = -1.0;

	bool IsActive() const;
	bool Expired() const;

	// Seconds remaining; returns a very-large finite value when unstamped so FMath::Min clamps as expected.
	double Remaining() const;
};

struct FMTFWaitOptions
{
	// Unset means "use the category default from UMTFTimeoutSettings". Either is multiplied by Scale and clamped to Deadline.Remaining().
	TOptional<double> MaxSeconds;

	// Negative-case waits: when the per-call cap is the limiter, suppress the timeout-error log and reset LastTimeoutFailure() to default; TestTotal exhaustion still logs.
	// No effect under -MTF.NoTimeouts (the wait runs forever); keep MaxSeconds tight, this is dead test time.
	bool bExpectTimeout = false;
};

class UMTFEnv;

// TGuardValue-shaped (saves on construct, restores on destroy) but only tightens TestDeadline; never relaxes an outer scope's tighter deadline.
struct FMTFDeadlineScope
{
	[[nodiscard]] FMTFDeadlineScope(UMTFEnv* InEnv, double TightenedCapSeconds);
	~FMTFDeadlineScope();

	FMTFDeadlineScope(const FMTFDeadlineScope&) = delete;
	FMTFDeadlineScope& operator=(const FMTFDeadlineScope&) = delete;
	FMTFDeadlineScope(FMTFDeadlineScope&&) = delete;
	FMTFDeadlineScope& operator=(FMTFDeadlineScope&&) = delete;

private:
	UMTFEnv* Env;
	FMTFDeadline Saved;
};
