// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MTFTimeoutTypes.h"

#include "E2E/MTFEnv.h"
#include "HAL/PlatformMisc.h"
#include "HAL/PlatformTime.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "Misc/Timespan.h"
#include "MTFTimeoutSettings.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(MTFTimeoutTypes)

namespace UE::MTF
{
	// Game-thread-only; every writer and reader runs on the GT, so no locking.
	static TOptional<bool> GTimeoutsSuppressedOverride;
	static TOptional<double> GTimeoutScaleOverride;

	void SetTimeoutsSuppressedOverride(TOptional<bool> Override)
	{
		check(IsInGameThread());

		GTimeoutsSuppressedOverride = Override;
	}

	TOptional<bool> GetTimeoutsSuppressedOverride()
	{
		return GTimeoutsSuppressedOverride;
	}

	bool AreTimeoutsSuppressed()
	{
		// The override is absolute: an explicit false beats -MTF.NoTimeouts, which otherwise suppresses unconditionally.
		if (GTimeoutsSuppressedOverride.IsSet())
		{
			return GTimeoutsSuppressedOverride.GetValue();
		}

		static const bool bCached = FParse::Param(FCommandLine::Get(), TEXT("MTF.NoTimeouts"));
		return bCached;
	}

	void SetTimeoutScaleOverride(TOptional<double> Override)
	{
		check(IsInGameThread());

		// The cmdline and settings reads guard against non-positive scales; an override that beats their max must too, or every deadline expires on first poll.
		if (Override.IsSet() && !ensure(Override.GetValue() > 0.0))
		{
			return;
		}

		GTimeoutScaleOverride = Override;
	}

	TOptional<double> GetTimeoutScaleOverride()
	{
		return GTimeoutScaleOverride;
	}

	FString BuildWorkerTimeoutArgs()
	{
		if (AreTimeoutsSuppressed())
		{
			return TEXT(" -MTF.NoTimeouts");
		}

		const double Scale = GetEffectiveTimeoutScale();
		if (Scale != 1.0)
		{
			return FString::Printf(TEXT(" -MTF.TimeoutScale=%.4f"), Scale);
		}

		return FString();
	}

	FGuid FoldTimeoutStateIntoConfigGuid(const FGuid& SuiteConfigGuid)
	{
		const FString WorkerTimeoutArgs = BuildWorkerTimeoutArgs();
		if (WorkerTimeoutArgs.IsEmpty())
		{
			return SuiteConfigGuid;
		}

		return FGuid::NewDeterministicGuid(FString::Printf(TEXT("%ls|%ls"), *SuiteConfigGuid.ToString(EGuidFormats::DigitsWithHyphens), *WorkerTimeoutArgs));
	}

	double GetEffectiveTimeoutScale()
	{
		if (GTimeoutScaleOverride.IsSet())
		{
			return GTimeoutScaleOverride.GetValue();
		}

		static const double CmdlineScale = []() -> double
		{
			double Parsed = 1.0;
			if (FParse::Value(FCommandLine::Get(), TEXT("MTF.TimeoutScale="), Parsed) && Parsed > 0.0)
			{
				return Parsed;
			}
			return 1.0;
		}();

		const UMTFTimeoutSettings* Settings = UMTFTimeoutSettings::Get();
		const double SettingsScale = (Settings != nullptr && Settings->Scale > 0.0) ? Settings->Scale : 1.0;

		// A debugger adds enough overhead to trip caps sized for undebugged runs.
		const bool bDebuggerScaleApplies = FPlatformMisc::IsDebuggerPresent() && Settings != nullptr && Settings->DebuggerScale > 0.0;
		const double DebuggerScale = bDebuggerScaleApplies ? Settings->DebuggerScale : 1.0;

		return FMath::Max3(CmdlineScale, SettingsScale, DebuggerScale);
	}
}

bool FMTFTimeoutFailure::IsValid() const
{
	return !Stage.IsNone();
}

bool FMTFDeadline::IsActive() const
{
	return DeadlineWallClock > 0.0;
}

bool FMTFDeadline::Expired() const
{
	if (UE::MTF::AreTimeoutsSuppressed())
	{
		return false;
	}

	if (DeadlineWallClock <= 0.0)
	{
		return false;
	}

	return FPlatformTime::Seconds() >= DeadlineWallClock;
}

double FMTFDeadline::Remaining() const
{
	if (UE::MTF::AreTimeoutsSuppressed() || DeadlineWallClock <= 0.0)
	{
		// Unstamped: report a very-large finite value so FMath::Min in callers behaves like "no extra constraint".
		return FTimespan::MaxValue().GetTotalSeconds();
	}

	return FMath::Max(0.0, DeadlineWallClock - FPlatformTime::Seconds());
}

FMTFDeadlineScope::FMTFDeadlineScope(UMTFEnv* InEnv, double TightenedCapSeconds)
	: Env(InEnv)
	, Saved(InEnv != nullptr ? InEnv->Deadline() : FMTFDeadline{})
{
	if (Env == nullptr)
	{
		return;
	}
	const double NewDeadline = FPlatformTime::Seconds() + TightenedCapSeconds;
	// Only tighten - never relax an already-tighter outer deadline.
	const bool bShouldTighten = Saved.DeadlineWallClock <= 0.0
		|| NewDeadline < Saved.DeadlineWallClock;
	if (bShouldTighten)
	{
		Env->TestDeadline = FMTFDeadline{ NewDeadline };
	}
}

FMTFDeadlineScope::~FMTFDeadlineScope()
{
	if (Env != nullptr)
	{
		Env->TestDeadline = Saved;
	}
}
