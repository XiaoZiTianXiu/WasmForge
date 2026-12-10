// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "DSP/Dsp.h"
#include "DSP/FloatArrayMath.h"
#include "IWaveformTransformation.h"
#include "Templates/UniquePtr.h"

#include "AudioAnalysisSubsystemTestTransformations.generated.h"

namespace Audio::AnalysisSubsystem::Tests
{
	class FTestGainTransformation : public IWaveTransformation
	{
	public:
		explicit FTestGainTransformation(float InGain)
			: Gain(InGain)
		{
		}

		virtual void ProcessAudio(FWaveformTransformationWaveInfo& InOutWaveInfo) const override
		{
			ArrayMultiplyByConstantInPlace(*InOutWaveInfo.Audio, Gain);
		}

	private:
		float Gain = 1.f;
	};

	class FTestKeepFirstChannelTransformation : public IWaveTransformation
	{
	public:
		virtual void ProcessAudio(FWaveformTransformationWaveInfo& InOutWaveInfo) const override
		{
			FAlignedFloatBuffer& Samples = *InOutWaveInfo.Audio;
			const int32 NumChannels = InOutWaveInfo.NumChannels;
			const int32 NumFrames = Samples.Num() / NumChannels;
			for (int32 Frame = 0; Frame < NumFrames; ++Frame)
			{
				Samples[Frame] = Samples[Frame * NumChannels];
			}
			Samples.SetNum(NumFrames);
			InOutWaveInfo.NumChannels = 1;
		}

		virtual bool CanChangeChannelCount() const override
		{
			return true;
		}
	};
}

/** Stands in for any level-changing transformation in Audio.Editor.AudioAnalysisSubsystem. */
UCLASS(Transient, NotBlueprintable, HideDropdown)
class UAudioAnalysisSubsystemTestGain : public UWaveformTransformationBase
{
	GENERATED_BODY()

public:
	float GainDb = 0.f;

	virtual Audio::FTransformationPtr CreateTransformation() const override
	{
		return MakeUnique<Audio::AnalysisSubsystem::Tests::FTestGainTransformation>(Audio::ConvertToLinear(GainDb));
	}

#if WITH_EDITOR
	virtual FString GetTransformationHash() const override
	{
		return FString::Printf(TEXT("AudioAnalysisSubsystemTestGain_%g"), GainDb);
	}
#endif
};

/** A transformation that changes the channel count, which the cook doesn't support. */
UCLASS(Transient, NotBlueprintable, HideDropdown)
class UAudioAnalysisSubsystemTestKeepFirstChannel : public UWaveformTransformationBase
{
	GENERATED_BODY()

public:
	virtual Audio::FTransformationPtr CreateTransformation() const override
	{
		return MakeUnique<Audio::AnalysisSubsystem::Tests::FTestKeepFirstChannelTransformation>();
	}

#if WITH_EDITOR
	virtual FString GetTransformationHash() const override
	{
		return TEXT("AudioAnalysisSubsystemTestKeepFirstChannel");
	}
#endif
};
