// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "Containers/UnrealString.h"
#include "Misc/CString.h"
#include "Misc/FrameRate.h"
#include "Misc/Optional.h"

namespace UE::CaptureManager::Private
{

// Parses an ffprobe rational string such as "30000/1001" or "90000/1".
// Returns unset unless it is a well-formed, strictly-positive rational.
inline TOptional<FFrameRate> ParseFFProbeRational(const FString& InValue)
{
	TArray<FString> Components;
	InValue.ParseIntoArray(Components, TEXT("/"));
	if (Components.Num() != 2)
	{
		return {};
	}

	const int32 Numerator = FCString::Atoi(*Components[0]);
	const int32 Denominator = FCString::Atoi(*Components[1]);
	if (Numerator <= 0 || Denominator <= 0)
	{
		return {};
	}

	return FFrameRate(Numerator, Denominator);
}

// Outcome of resolving the video frame rate from the ffprobe fields.
enum class EFFProbeFrameRateResolution : uint8
{
	BaseRateTrusted,    // r_frame_rate is a plausible rate and agrees with avg_frame_rate (or there is no average); kept r_frame_rate
	AmbiguousFrameRate, // r_frame_rate is a plausible rate but disagrees with avg_frame_rate; kept r_frame_rate, but the disagreement is suspicious
	VariableFrameRate,  // r_frame_rate is not a plausible rate (a collapsed timescale); used avg_frame_rate
	BaseRateMissing,    // no r_frame_rate; used avg_frame_rate
	NoRate,             // nothing usable
};

struct FResolvedFrameRate
{
	FFrameRate Rate;
	EFFProbeFrameRateResolution Resolution = EFFProbeFrameRateResolution::NoRate;
};

// Above this a declared rate is not a real capture rate - even high-speed capture
// (120, 240, 960 fps) stays well below it, while a collapsed container timescale runs
// far above. One boundary drives several actions off the same idea: the resolver
// substitutes the average above it, the caller warns on the residual case it cannot
// substitute, and the suspicious-rate gate downstream (in CaptureDataCore) flags the
// persisted rate - so "implausible" means the same thing at ingest and at the asset.
constexpr double PlausibleFrameRateCeilingFps = 5000.0;

// Chooses the video frame rate from the parsed ffprobe fields.
//
// r_frame_rate is an exact rational and, for a real capture, the correct rate. It only
// becomes meaningless when ffprobe cannot report a single rate for variable-frame-rate
// media and collapses it to the container timestamp tick rate (e.g. 90000/1 for a 90 kHz
// QuickTime clock) - a value far above any real capture rate. So the base rational is
// overridden only when it is not a plausible capture rate at all; a plausible declared
// rate is always kept, even when it disagrees with the measured average, because we
// cannot tell a genuine capture running below its declared rate (thermal throttling, a
// mislabeled nominal) from a real difference - that disagreement is flagged instead.
//
// A file whose declared rate is plausible - every file that reported a real capture rate
// before - keeps that exact rational, so its assigned rate is unchanged.
inline FResolvedFrameRate ResolveFFProbeFrameRate(
	const TOptional<FFrameRate>& InBaseRate,
	const TOptional<FFrameRate>& InAverageRate)
{
	// How far a plausible base may sit from the average before the disagreement is worth
	// flagging. This only gates the suspicious flag, never which rate is chosen.
	constexpr double AgreementFactor = 1.5;

	if (InBaseRate.IsSet())
	{
		if (InBaseRate->AsDecimal() > PlausibleFrameRateCeilingFps)
		{
			// The declared rate is not a real capture rate - a collapsed timescale. Use the
			// measured average if there is one; otherwise there is nothing to fall back to,
			// and the implausible base is kept (caught by the downstream suspicious gate).
			if (InAverageRate.IsSet())
			{
				return { *InAverageRate, EFFProbeFrameRateResolution::VariableFrameRate };
			}

			return { *InBaseRate, EFFProbeFrameRateResolution::BaseRateTrusted };
		}

		// The declared rate is plausible - keep it. We do not overwrite a real declared
		// rate with a guess, but a meaningful disagreement with the average is flagged so
		// the caller can surface it.
		if (InAverageRate.IsSet())
		{
			const double High = FMath::Max(InBaseRate->AsDecimal(), InAverageRate->AsDecimal());
			const double Low = FMath::Min(InBaseRate->AsDecimal(), InAverageRate->AsDecimal());
			if (Low > 0.0 && High > Low * AgreementFactor)
			{
				return { *InBaseRate, EFFProbeFrameRateResolution::AmbiguousFrameRate };
			}
		}

		return { *InBaseRate, EFFProbeFrameRateResolution::BaseRateTrusted };
	}

	if (InAverageRate.IsSet())
	{
		return { *InAverageRate, EFFProbeFrameRateResolution::BaseRateMissing };
	}

	return { FFrameRate(), EFFProbeFrameRateResolution::NoRate };
}

} // namespace UE::CaptureManager::Private
