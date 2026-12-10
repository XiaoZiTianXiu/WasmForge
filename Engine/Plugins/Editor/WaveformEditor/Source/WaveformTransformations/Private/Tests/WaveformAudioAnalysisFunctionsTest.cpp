// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "DSP/Dsp.h"
#include "WaveformAudioAnalysisFunctions.h"

BEGIN_DEFINE_SPEC(
	FWaveformAudioAnalysisFunctionsSpec,
	TEXT("Audio.WaveformEditor.AnalysisFunctions"),
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

	static constexpr float SampleRate = 48000.f;

	static Audio::FAlignedFloatBuffer MakeMonoSine(float InAmplitude, float InSeconds)
	{
		const int32 NumFrames = FMath::RoundToInt(SampleRate * InSeconds);
		Audio::FAlignedFloatBuffer Buffer;
		Buffer.SetNumUninitialized(NumFrames);
		for (int32 FrameIndex = 0; FrameIndex < NumFrames; ++FrameIndex)
		{
			Buffer[FrameIndex] = InAmplitude * FMath::Sin(UE_TWO_PI * 1000.f * FrameIndex / SampleRate);
		}
		return Buffer;
	}

END_DEFINE_SPEC(FWaveformAudioAnalysisFunctionsSpec)

void FWaveformAudioAnalysisFunctionsSpec::Define()
{
	Describe(TEXT("GetRMSPeak"), [this]()
	{
		// 0.2 s is analyzed as one buffer, 1 s through the meter factory; both paths must agree on units and gating.
		for (const float Seconds : {0.2f, 1.f})
		{
			// No '.' in the name, since it separates the parts of a test's path.
			const FString Length = FString::Printf(TEXT("(%d ms)"), FMath::RoundToInt(Seconds * 1000.f));

			It(FString::Printf(TEXT("returns a linear RMS for an audible tone %s"), *Length), [this, Seconds]()
			{
				const float RMSPeak = WaveformAudioAnalysis::GetRMSPeak(MakeMonoSine(0.5f, Seconds), SampleRate, 1);
				TestTrue(FString::Printf(TEXT("RMS peak %f is a linear amplitude below the tone's 0.354 RMS"), RMSPeak), RMSPeak > 0.f && RMSPeak <= 0.36f);
			});

			It(FString::Printf(TEXT("returns 0 for a tone below -70 dBFS %s"), *Length), [this, Seconds]()
			{
				const float Amplitude = Audio::ConvertToLinear(-80.f);
				// Exact comparison: this tone's ungated linear RMS is smaller than TestEqual's default tolerance
				TestEqual(TEXT("RMS peak"), WaveformAudioAnalysis::GetRMSPeak(MakeMonoSine(Amplitude, Seconds), SampleRate, 1), 0.f, 0.f);
			});

			It(FString::Printf(TEXT("returns 0 for digital silence %s"), *Length), [this, Seconds]()
			{
				TestEqual(TEXT("RMS peak"), WaveformAudioAnalysis::GetRMSPeak(MakeMonoSine(0.f, Seconds), SampleRate, 1), 0.f, 0.f);
			});
		}
	});
}

#endif // WITH_DEV_AUTOMATION_TESTS
