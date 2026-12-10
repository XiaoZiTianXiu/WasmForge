// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Sound/SoundWavePCMBuffer.h"

#include "Math/UnrealMathUtility.h"
#include "Misc/ScopeLock.h"
#include "Sound/SoundGenerator.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(SoundWavePCMBuffer)

namespace UE::Audio::SoundWavePCMBufferPrivate
{
	class FPCMBufferGenerator : public ISoundGenerator
	{
	public:
		FPCMBufferGenerator(TSharedRef<const USoundWavePCMBuffer::FPCMData, ESPMode::ThreadSafe> InData, int32 InStartSample, bool bInLooping)
			: Data(MoveTemp(InData))
			, Position(InStartSample)
			, bLooping(bInLooping && !Data->Samples.IsEmpty())
		{
		}

		virtual int32 OnGenerateAudio(float* OutAudio, int32 NumSamples) override
		{
			const TArray<int16>& Samples = Data->Samples;
			int32 NumWritten = 0;
			while (NumWritten < NumSamples)
			{
				if (Position >= Samples.Num())
				{
					if (!bLooping)
					{
						break;
					}
					Position = 0;
				}
				const int32 NumToCopy = FMath::Min(NumSamples - NumWritten, Samples.Num() - Position);
				for (int32 Index = 0; Index < NumToCopy; ++Index)
				{
					OutAudio[NumWritten + Index] = Samples[Position + Index] / 32768.0f;
				}
				Position += NumToCopy;
				NumWritten += NumToCopy;
			}
			return NumWritten;
		}

		virtual int32 GetDesiredNumSamplesToRenderPerCallback() const override
		{
			return 256 * Data->NumChannels;
		}

		virtual bool IsFinished() const override
		{
			return !bLooping && Position >= Data->Samples.Num();
		}

	private:
		TSharedRef<const USoundWavePCMBuffer::FPCMData, ESPMode::ThreadSafe> Data;
		int32 Position;
		bool bLooping;
	};
}

USoundWavePCMBuffer::USoundWavePCMBuffer(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	bProcedural = true;
	// Without it a stopped procedural source cuts off with a click.
	bRequiresStopFade = true;
	PCMData = MakeShared<FPCMData, ESPMode::ThreadSafe>();
}

void USoundWavePCMBuffer::SetPCMData(TArray<int16> InSamples, int32 InNumChannels, int32 InSampleRate)
{
	// An empty recording has no channels; it still makes a valid, silent wave.
	if (InNumChannels <= 0 || InSampleRate <= 0)
	{
		InSamples.Reset();
		InNumChannels = FMath::Max(InNumChannels, 1);
		InSampleRate = InSampleRate > 0 ? InSampleRate : 48000;
	}
	const int32 NumWholeFrames = InSamples.Num() / InNumChannels;
	InSamples.SetNum(NumWholeFrames * InNumChannels);

	TSharedRef<FPCMData, ESPMode::ThreadSafe> NewData = MakeShared<FPCMData, ESPMode::ThreadSafe>();
	NewData->Samples = MoveTemp(InSamples);
	NewData->NumChannels = InNumChannels;
	NewData->SampleRate = InSampleRate;

	NumChannels = InNumChannels;
	SetSampleRate(InSampleRate);
	SetNumFrames(NumWholeFrames);
	TotalSamples = NumWholeFrames;
	Duration = static_cast<float>(NumWholeFrames) / InSampleRate;

	FScopeLock Lock(&PCMDataSection);
	PCMData = MoveTemp(NewData);
}

TArray<int16> USoundWavePCMBuffer::GetPCMData() const
{
	FScopeLock Lock(&PCMDataSection);
	return PCMData->Samples;
}

ISoundGeneratorPtr USoundWavePCMBuffer::CreateSoundGenerator(const FSoundGeneratorInitParams& InParams)
{
	using namespace UE::Audio::SoundWavePCMBufferPrivate;

	TSharedPtr<const FPCMData, ESPMode::ThreadSafe> Data;
	{
		FScopeLock Lock(&PCMDataSection);
		Data = PCMData;
	}

	// An empty wave still gets a generator, one that has already finished, so its voice ends.
	const int64 NumFrames = Data->Samples.Num() / Data->NumChannels;
	int64 StartFrame = FMath::Max<int64>(0, FMath::FloorToInt64(static_cast<double>(InParams.StartTime) * Data->SampleRate));
	// The start time can run past the end when a looping sound is restored from virtualization.
	StartFrame = (IsLooping() && NumFrames > 0) ? StartFrame % NumFrames : FMath::Min(StartFrame, NumFrames);
	return MakeShared<FPCMBufferGenerator, ESPMode::ThreadSafe>(Data.ToSharedRef(), static_cast<int32>(StartFrame) * Data->NumChannels, IsLooping());
}

void USoundWavePCMBuffer::GetResourceSizeEx(FResourceSizeEx& CumulativeResourceSize)
{
	Super::GetResourceSizeEx(CumulativeResourceSize);

	FScopeLock Lock(&PCMDataSection);
	CumulativeResourceSize.AddDedicatedSystemMemoryBytes(PCMData->Samples.GetAllocatedSize());
}
