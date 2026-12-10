// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Audio.h"
#include "Sound/SoundWave.h"
#include "UObject/UnrealType.h"
#include "WaveformTransformationTrimFade.h"

BEGIN_DEFINE_SPEC(
	FWaveformTransformationCookSpec,
	TEXT("Audio.WaveformEditor.Transformations.Cook"),
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

	static constexpr int32 SampleRate = 48000;
	static constexpr double TrimEndSeconds = 0.5;

	USoundWave* Wave = nullptr;
	UWaveformTransformationTrimFade* Trim = nullptr;
	const FName PcmFormat = TEXT("PCM");

	// One second of mono sine, quiet enough that the cook doesn't clip-normalize it.
	void InitWave()
	{
		TArray<int16> Samples;
		Samples.SetNumUninitialized(SampleRate);
		for (int32 Index = 0; Index < SampleRate; ++Index)
		{
			Samples[Index] = static_cast<int16>(16384.f * FMath::Sin(UE_TWO_PI * 440.f * Index / SampleRate));
		}

		TArray<uint8> WaveFile;
		SerializeWaveFile(WaveFile, reinterpret_cast<const uint8*>(Samples.GetData()), Samples.Num() * sizeof(int16), 1, SampleRate);

		Wave = NewObject<USoundWave>();
		Wave->LoadingBehavior = ESoundWaveLoadingBehavior::ForceInline;
		Wave->RawData.UpdatePayload(FSharedBuffer::Clone(WaveFile.GetData(), WaveFile.Num()));
		Wave->SetSampleRate(SampleRate);
		Wave->NumChannels = 1;
		Wave->TotalSamples = Samples.Num();
		Wave->Duration = 1.f;
		Wave->InvalidateCompressedData();
	}

	// Scripts assign wave.transformations through set_editor_property, which notifies the wave.
	void NotifyTransformationsChanged()
	{
		FPropertyChangedEvent ChangedEvent(FindFProperty<FProperty>(USoundWave::StaticClass(), GET_MEMBER_NAME_CHECKED(USoundWave, Transformations)));
		Wave->PostEditChangeProperty(ChangedEvent);
	}

	void ExpectCookedFraction(SIZE_T UntrimmedSize, double Expected)
	{
		const SIZE_T TrimmedSize = Wave->GetCompressedDataSize(PcmFormat);
		const double Fraction = static_cast<double>(TrimmedSize) / UntrimmedSize;
		TestTrue(FString::Printf(TEXT("Cooked size fraction %.3f is near %.3f"), Fraction, Expected), FMath::IsNearlyEqual(Fraction, Expected, 0.05));
	}

END_DEFINE_SPEC(FWaveformTransformationCookSpec)

void FWaveformTransformationCookSpec::Define()
{
	BeforeEach([this]()
	{
		InitWave();
		Trim = NewObject<UWaveformTransformationTrimFade>(Wave);
	});

	It(TEXT("cooks the trimmed audio once a trim is assigned"), [this]()
	{
		const SIZE_T UntrimmedSize = Wave->GetCompressedDataSize(PcmFormat);
		if (!TestTrue(TEXT("Untrimmed wave cooked"), UntrimmedSize > 0))
		{
			return;
		}

		Trim->EndTime = TrimEndSeconds;
		Wave->Transformations = { Trim };
		NotifyTransformationsChanged();

		ExpectCookedFraction(UntrimmedSize, TrimEndSeconds);
	});

	It(TEXT("recooks when an attached trim is edited and the array re-set"), [this]()
	{
		const SIZE_T UntrimmedSize = Wave->GetCompressedDataSize(PcmFormat);
		if (!TestTrue(TEXT("Untrimmed wave cooked"), UntrimmedSize > 0))
		{
			return;
		}

		Wave->Transformations = { Trim };
		NotifyTransformationsChanged();
		ExpectCookedFraction(UntrimmedSize, 1.0);

		Trim->EndTime = TrimEndSeconds;
		NotifyTransformationsChanged();
		ExpectCookedFraction(UntrimmedSize, TrimEndSeconds);
	});
}

#endif // WITH_DEV_AUTOMATION_TESTS
