// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "AsyncFunctionResult/AsyncFunctionResult.h"
#include "AudioDefines.h"
#include "AudioParameter.h"
#include "Containers/Array.h"
#include "Math/Transform.h"
#include "UObject/NameTypes.h"
#include "UObject/ObjectPtr.h"

#include "AudioAnalysisTypes.generated.h"

class USoundBase;
class USoundWave;

/** Optional measurements, off by default because they cost extra time. */
USTRUCT(meta = (PythonType))
struct FAudioAnalysisSettings
{
	GENERATED_BODY()

	/** Fills OnsetTimesSeconds and OnsetStrengths, detected on a mono downmix. */
	UPROPERTY(meta = (PythonReadWrite))
	bool bAnalyzeOnsets = false;

	/** Fills LoudnessCurve. */
	UPROPERTY(meta = (PythonReadWrite))
	bool bAnalyzeLoudnessCurve = false;

	/** Spacing of LoudnessCurve points, at least 0.1. Rounded to a whole number of the 0.1 s BS.1770 block steps; longer than the sound gives one point. */
	UPROPERTY(meta = (PythonReadWrite))
	float LoudnessCurveIntervalSeconds = 0.1f;

	/** Fills LoudnessRangeLu. */
	UPROPERTY(meta = (PythonReadWrite))
	bool bAnalyzeLoudnessRange = false;

	/** dBFS level, at most 0, a sample must reach to count as sound, for bIsSilent and the leading and trailing silence. */
	UPROPERTY(meta = (PythonReadWrite))
	float SilenceThresholdDb = -60.f;
};

/** Measurements of one channel on its own. */
USTRUCT(meta = (PythonType))
struct FAudioChannelAnalysis
{
	GENERATED_BODY()

	/** Speaker position, in the sound's own channel order: Mono, or the mixer's name for it (FrontLeft, FrontRight, FrontCenter, LowFrequency, SideLeft, SideRight, BackLeft, BackRight). An ambisonic sound's channels are its AmbiX components W, Y, Z and X. */
	UPROPERTY(meta = (PythonReadOnly))
	FName ChannelName;

	/** BS.1770-4 gated loudness of this channel alone, unweighted. */
	UPROPERTY(meta = (PythonReadOnly))
	float IntegratedLoudnessLufs = MIN_VOLUME_DECIBELS;

	UPROPERTY(meta = (PythonReadOnly))
	float SamplePeakDb = MIN_VOLUME_DECIBELS;

	/** BS.1770-4 Annex 2 true peak, in dBTP. */
	UPROPERTY(meta = (PythonReadOnly))
	float TruePeakDb = MIN_VOLUME_DECIBELS;

	UPROPERTY(meta = (PythonReadOnly))
	float RmsDb = MIN_VOLUME_DECIBELS;

	/** Mean sample value, linear (1 is full scale). */
	UPROPERTY(meta = (PythonReadOnly))
	float DcOffset = 0.f;
};

/** One point of a loudness curve. */
USTRUCT(meta = (PythonType))
struct FAudioLoudnessCurvePoint
{
	GENERATED_BODY()

	/** Center of the 400 ms block. */
	UPROPERTY(meta = (PythonReadOnly))
	float TimeSeconds = 0.f;

	/** Loudness of the 400 ms block centered on TimeSeconds. */
	UPROPERTY(meta = (PythonReadOnly))
	float MomentaryLufs = MIN_VOLUME_DECIBELS;

	/** Loudness of the 3 s ending at TimeSeconds, or of everything before it near the start. */
	UPROPERTY(meta = (PythonReadOnly))
	float ShortTermLufs = MIN_VOLUME_DECIBELS;
};

/**
 * Loudness, peak and defect measurements of one sound. dB values are dBFS unless named otherwise. Every dB, LUFS or LU
 * value that is mathematically undefined holds FloorDb: the loudness and peak of digital silence, and the gated
 * loudness of a sound too short for a 400 ms block. Loudness channel weights follow the sound's own speaker layout. An
 * ambisonic sound (bIsAmbisonics, four channels) is measured on W alone, so it reads the same from any direction: an
 * engine convention, as BS.1770 has no method for scene-based audio.
 */
USTRUCT(meta = (PythonType))
struct FAudioAnalysisReport
{
	GENERATED_BODY()

	/** The engine's silence level, MIN_VOLUME_DECIBELS (-160): below any real measurement (the BS.1770 absolute gate is -70 LUFS). */
	static constexpr float FloorDb = MIN_VOLUME_DECIBELS;

	UPROPERTY(meta = (PythonReadOnly))
	TObjectPtr<USoundBase> Sound;

	/** True if the measurement is of a render (mixer output) rather than of a wave's transformed imported audio. */
	UPROPERTY(meta = (PythonReadOnly))
	bool bRendered = false;

	UPROPERTY(meta = (PythonReadOnly))
	int32 SampleRate = 0;

	UPROPERTY(meta = (PythonReadOnly))
	int32 NumChannels = 0;

	/** After any trim. */
	UPROPERTY(meta = (PythonReadOnly))
	int32 NumFrames = 0;

	/** After any trim. */
	UPROPERTY(meta = (PythonReadOnly))
	float DurationSeconds = 0.f;

	/**
	 * BS.1770-4 gated integrated loudness. Matches the USoundWave LUFS that UWaveformEditorSubsystem::AnalyzeLoudness and
	 * the Waveform Editor store, which use -inf where this uses FloorDb. The value stored on import ignores
	 * transformations, so it differs for a wave that has them until one of those re-measures it.
	 */
	UPROPERTY(meta = (PythonReadOnly))
	float IntegratedLoudnessLufs = FloorDb;

	/** K-weighted loudness of the whole sound with no gating, defined for any length (so one-shots under 400 ms get a value). */
	UPROPERTY(meta = (PythonReadOnly))
	float UngatedLoudnessLufs = FloorDb;

	/** Loudest 400 ms block. FloorDb for a sound too short for one. */
	UPROPERTY(meta = (PythonReadOnly))
	float MaxMomentaryLoudnessLufs = FloorDb;

	/** Loudest 3 s window. A sound shorter than 3 s counts as one window, so this equals UngatedLoudnessLufs. */
	UPROPERTY(meta = (PythonReadOnly))
	float MaxShortTermLoudnessLufs = FloorDb;

	/** EBU Tech 3342 loudness range. 0 unless FAudioAnalysisSettings::bAnalyzeLoudnessRange, or when the sound is shorter than 3 s. */
	UPROPERTY(meta = (PythonReadOnly))
	float LoudnessRangeLu = 0.f;

	/** Above 0 when transformations push the wave past full scale, which makes the cook scale it down to fit. */
	UPROPERTY(meta = (PythonReadOnly))
	float SamplePeakDb = FloorDb;

	/** BS.1770-4 Annex 2 true peak, in dBTP. */
	UPROPERTY(meta = (PythonReadOnly))
	float TruePeakDb = FloorDb;

	/** RMS of every sample of every channel. */
	UPROPERTY(meta = (PythonReadOnly))
	float RmsDb = FloorDb;

	/** True if no sample reaches FAudioAnalysisSettings::SilenceThresholdDb. */
	UPROPERTY(meta = (PythonReadOnly))
	bool bIsSilent = false;

	/** Time before the first sample that reaches SilenceThresholdDb. The whole duration if bIsSilent. */
	UPROPERTY(meta = (PythonReadOnly))
	float LeadingSilenceSeconds = 0.f;

	/** Time after the last sample that reaches SilenceThresholdDb. The whole duration if bIsSilent. */
	UPROPERTY(meta = (PythonReadOnly))
	float TrailingSilenceSeconds = 0.f;

	/**
	 * Step from the last frame back to the first, relative to the RMS frame-to-frame step of the same channel, for the
	 * worst channel. A clean loop of a sine reads about +3 dB; a click at the seam reads far higher.
	 */
	UPROPERTY(meta = (PythonReadOnly))
	float LoopSeamJumpDb = FloorDb;

	/** Pearson correlation of left and right, from -1 to 1. 0 unless the sound has two channels, or if a channel is constant. */
	UPROPERTY(meta = (PythonReadOnly))
	float ChannelCorrelation = 0.f;

	/** Energy of (L-R)/2 relative to (L+R)/2. FloorDb means identical channels (fake stereo); -FloorDb means opposite ones. FloorDb unless the sound has two channels. */
	UPROPERTY(meta = (PythonReadOnly))
	float SideToMidDb = FloorDb;

	/** One entry per channel, in the sound's channel order. */
	UPROPERTY(meta = (PythonReadOnly))
	TArray<FAudioChannelAnalysis> Channels;

	/** Onset times in ascending order. Empty unless FAudioAnalysisSettings::bAnalyzeOnsets. */
	UPROPERTY(meta = (PythonReadOnly))
	TArray<float> OnsetTimesSeconds;

	/** Strength of each onset in OnsetTimesSeconds. Relative: compare onsets of one sound, not across sounds. */
	UPROPERTY(meta = (PythonReadOnly))
	TArray<float> OnsetStrengths;

	/** Empty unless FAudioAnalysisSettings::bAnalyzeLoudnessCurve. */
	UPROPERTY(meta = (PythonReadOnly))
	TArray<FAudioLoudnessCurvePoint> LoudnessCurve;
};

/** How UAudioAnalysisSubsystem::AnalyzeSoundWaveDifference compares two sounds. */
USTRUCT(meta = (PythonType))
struct FAudioDifferenceSettings
{
	GENERATED_BODY()

	/**
	 * dBFS level a sample's difference must reach to count, for the difference regions. The default sits just above one
	 * 16-bit step (-90.3 dBFS), so rounding to 16 bits doesn't count.
	 */
	UPROPERTY(meta = (PythonReadWrite))
	float ThresholdDb = -90.f;

	/** Shifts Other by the offset, within MaxAlignmentSeconds either way, that best matches Reference before comparing. */
	UPROPERTY(meta = (PythonReadWrite))
	bool bAlign = false;

	/** Largest shift bAlign tries, more than 0 and at most 1. */
	UPROPERTY(meta = (PythonReadWrite))
	float MaxAlignmentSeconds = 0.1f;
};

/** A stretch of time where the difference reaches FAudioDifferenceSettings::ThresholdDb. Differences less than 10 ms apart are one region. */
USTRUCT(meta = (PythonType))
struct FAudioDifferenceRegion
{
	GENERATED_BODY()

	/** On Reference's timeline: the first differing frame. Negative where an aligned Other starts before Reference. */
	UPROPERTY(meta = (PythonReadOnly))
	float StartSeconds = 0.f;

	/** On Reference's timeline: the end of the last differing frame. */
	UPROPERTY(meta = (PythonReadOnly))
	float EndSeconds = 0.f;

	UPROPERTY(meta = (PythonReadOnly))
	float MaxDifferenceDb = MIN_VOLUME_DECIBELS;
};

/** The difference in one channel. */
USTRUCT(meta = (PythonType))
struct FAudioChannelDifference
{
	GENERATED_BODY()

	/** Speaker position, as in FAudioChannelAnalysis::ChannelName. */
	UPROPERTY(meta = (PythonReadOnly))
	FName ChannelName;

	UPROPERTY(meta = (PythonReadOnly))
	float MaxDifferenceDb = MIN_VOLUME_DECIBELS;

	UPROPERTY(meta = (PythonReadOnly))
	float ResidualRmsDb = MIN_VOLUME_DECIBELS;

	/** In time order. Empty if no difference in this channel reaches the threshold. */
	UPROPERTY(meta = (PythonReadOnly))
	TArray<FAudioDifferenceRegion> DifferenceRegions;
};

/**
 * Null test of two sounds: Other minus Reference, sample by sample, after any alignment. Where one sound has no frame for
 * the other's, it counts as silence, so a longer tail is a difference. dB values are dBFS; a difference of digital
 * silence holds FloorDb.
 */
USTRUCT(meta = (PythonType))
struct FAudioDifferenceReport
{
	GENERATED_BODY()

	static constexpr float FloorDb = MIN_VOLUME_DECIBELS;

	UPROPERTY(meta = (PythonReadOnly))
	TObjectPtr<USoundWave> Reference;

	UPROPERTY(meta = (PythonReadOnly))
	TObjectPtr<USoundWave> Other;

	UPROPERTY(meta = (PythonReadOnly))
	int32 SampleRate = 0;

	UPROPERTY(meta = (PythonReadOnly))
	int32 NumChannels = 0;

	/** True if both have the same number of frames and every sample is equal, with no alignment offset. */
	UPROPERTY(meta = (PythonReadOnly))
	bool bBitIdentical = false;

	/** Frames Other starts later than Reference: Other's frame N + AlignmentOffsetFrames is compared with Reference's frame N. 0 unless FAudioDifferenceSettings::bAlign. */
	UPROPERTY(meta = (PythonReadOnly))
	int32 AlignmentOffsetFrames = 0;

	/** Other's frames minus Reference's. */
	UPROPERTY(meta = (PythonReadOnly))
	int32 LengthDifferenceFrames = 0;

	/** Frames from the earlier start of the two to the later end, after alignment. */
	UPROPERTY(meta = (PythonReadOnly))
	int32 NumFramesCompared = 0;

	UPROPERTY(meta = (PythonReadOnly))
	float MaxDifferenceDb = FloorDb;

	/** RMS of the difference over every sample of every channel. */
	UPROPERTY(meta = (PythonReadOnly))
	float ResidualRmsDb = FloorDb;

	/** Energy of the difference relative to Reference's. -FloorDb when Reference is silent and the difference isn't. */
	UPROPERTY(meta = (PythonReadOnly))
	float ResidualRelativeDb = FloorDb;

	/** Where any channel's difference reaches the threshold, in time order. Empty if none does. */
	UPROPERTY(meta = (PythonReadOnly))
	TArray<FAudioDifferenceRegion> DifferenceRegions;

	/** One entry per channel, in the sounds' channel order. */
	UPROPERTY(meta = (PythonReadOnly))
	TArray<FAudioChannelDifference> Channels;
};

/** A parameter change partway through a render. */
USTRUCT(meta = (PythonType))
struct FAudioRenderParameterEvent
{
	GENERATED_BODY()

	/** When to apply it, from the start of the render. Applied at the start of the 256-frame render block that contains this time. */
	UPROPERTY(meta = (PythonReadWrite))
	float TimeSeconds = 0.f;

	/** Set like the sound's other parameters. A Trigger parameter fires the trigger. */
	UPROPERTY(meta = (PythonReadWrite))
	FAudioParameter Parameter;
};

/** How to render a sound offline. */
USTRUCT(meta = (PythonType))
struct FAudioRenderSettings
{
	GENERATED_BODY()

	/** The longest render, DurationSeconds (or the sound's own length) plus TailSeconds. */
	static constexpr float MaxRenderSeconds = 600.f;

	/** How long to play the sound. It's stopped at the first 256-frame render block that starts at or after this time, and the render is cut to this length plus TailSeconds. 0 plays it until it finishes, which a looping sound never does. */
	UPROPERTY(meta = (PythonReadWrite))
	float DurationSeconds = 0.f;

	/** How long to keep rendering after the sound stops, for release, reverb and delay tails. */
	UPROPERTY(meta = (PythonReadWrite))
	float TailSeconds = 0.f;

	/** Set before the sound plays; a MetaSound takes them as its inputs' starting values. Each needs a name and a type, and a MetaSound must declare it as an input of that type. */
	UPROPERTY(meta = (PythonReadWrite))
	TArray<FAudioParameter> Parameters;

	/** Parameter changes during the render, checked like Parameters. Each must come before DurationSeconds when that's set. */
	UPROPERTY(meta = (PythonReadWrite))
	TArray<FAudioRenderParameterEvent> ParameterEvents;

	/** Plays the sound at SourceTransform with its attenuation and spatialization, heard by a listener at the origin facing +X. Otherwise the sound plays unspatialized, as the editor previews it. */
	UPROPERTY(meta = (PythonReadWrite))
	bool bSpatialize = false;

	/** Where the sound plays when bSpatialize is set, in centimeters. */
	UPROPERTY(meta = (PythonReadWrite))
	FTransform SourceTransform;

	/** Captures the main submix output before its effects (dynamics on the project's main submix, for example) rather than after them. */
	UPROPERTY(meta = (PythonReadWrite))
	bool bBypassMainSubmixEffects = false;
};

/** Completes with one report per input sound, in input order. */
UCLASS(MinimalAPI)
class UAudioAnalysisReportsResult : public UAsyncFunctionResult
{
	GENERATED_BODY()

public:
	bool SetValue(TArray<FAudioAnalysisReport>&& InValue)
	{
		return MaybeBroadcastSuccessfulCompletion(MoveTemp(InValue), Value);
	}

	UPROPERTY(meta = (PythonReadOnly))
	TArray<FAudioAnalysisReport> Value;
};

/** Completes with the difference report. */
UCLASS(MinimalAPI)
class UAudioDifferenceResult : public UAsyncFunctionResult
{
	GENERATED_BODY()

public:
	bool SetValue(FAudioDifferenceReport&& InValue)
	{
		return MaybeBroadcastSuccessfulCompletion(MoveTemp(InValue), Value);
	}

	UPROPERTY(meta = (PythonReadOnly))
	FAudioDifferenceReport Value;
};

/** Completes with one rendered Sound Wave per input sound, in input order. */
UCLASS(MinimalAPI)
class UAudioRenderResult : public UAsyncFunctionResult
{
	GENERATED_BODY()

public:
	bool SetValue(TArray<TObjectPtr<USoundWave>>&& InValue)
	{
		return MaybeBroadcastSuccessfulCompletion(MoveTemp(InValue), Value);
	}

	UPROPERTY(meta = (PythonReadOnly))
	TArray<TObjectPtr<USoundWave>> Value;
};
