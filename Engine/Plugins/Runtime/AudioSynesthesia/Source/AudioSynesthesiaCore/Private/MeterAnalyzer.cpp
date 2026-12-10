// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.


#include "MeterAnalyzer.h"


namespace Audio
{
	FMeterAnalyzer::FMeterAnalyzer(float InSampleRate, int32 InNumChannels, const FMeterAnalyzerSettings& InSettings)
	: EnvelopeFollower(FEnvelopeFollowerInitParams{InSampleRate, InNumChannels, static_cast<float>(InSettings.MeterAttackTime), static_cast<float>(InSettings.MeterReleaseTime), InSettings.MeterPeakMode, InSettings.bIsAnalog })
	, Settings(InSettings)
	, SampleRate(InSampleRate)
	, NumChannels(InNumChannels)
	{
		if (!ensure(NumChannels > 0))
		{
			NumChannels = 1;
		}
		if (!ensure(SampleRate > 0.f))
		{
			SampleRate = 48000.f;
		}

		EnvelopeDataPerChannel.AddDefaulted(NumChannels);
		ClippingDataPerChannel.AddDefaulted(NumChannels);
		PeakHoldFrames = FMath::Max(1, FMath::RoundToInt(static_cast<float>(InSettings.PeakHoldTime) * SampleRate / 1000.f));
	}

	FMeterAnalyzerResults FMeterAnalyzer::ProcessAudio(TArrayView<const float> InSampleView)
	{
		// Feed audio through the envelope followers
		const float* InData = InSampleView.GetData();
		const int32 NumSamples = InSampleView.Num();
		const int32 NumFrames = NumSamples / NumChannels;

		check((NumSamples % NumChannels) == 0);

		// Reset the clipping data for next block of audio
		for (int32 ChannelIndex = 0; ChannelIndex < NumChannels; ChannelIndex++)
		{
			ClippingDataPerChannel[ChannelIndex].ClippingValue = 0.0f;
			ClippingDataPerChannel[ChannelIndex].NumSamplesClipping = 0;
		}

		for (int32 i = 0; i < NumSamples; i++)
		{
			if (FMath::Abs(InData[i]) > Settings.ClippingThreshold)
			{
				const int32 ChannelIndex = i % NumChannels;
				FClippingData& ClippingData = ClippingDataPerChannel[ChannelIndex];

				// Track how many samples clipped in this block
				ClippingData.NumSamplesClipping++;

				// Track the max clipping magnitude in this block of audio, so negative samples count too
				ClippingData.ClippingValue = FMath::Max(ClippingData.ClippingValue, FMath::Abs(InData[i]));
			}
		}

		EnvelopeBuffer.Reset(NumSamples);
		EnvelopeBuffer.AddUninitialized(NumSamples);
		EnvelopeFollower.ProcessAudio(InData, NumFrames, EnvelopeBuffer.GetData());

		// Find peaks in the envelope.
		const float* Envelope = EnvelopeBuffer.GetData();
		for (int32 ChannelIndex = 0; ChannelIndex < NumChannels; ChannelIndex++)
		{
			FEnvelopeData& EnvelopeData = EnvelopeDataPerChannel[ChannelIndex];
			// Reset max envelope and peak data.
			EnvelopeData.MaxEnvelopeValue = 0.f;
			EnvelopeData.MaxPeakValue = 0.f;

			for (int32 SampleIndex = ChannelIndex; SampleIndex < NumSamples; SampleIndex += NumChannels)
			{
				const float EnvelopeValue = Envelope[SampleIndex];

				// Get maximum value in envelope.
				EnvelopeData.MaxEnvelopeValue = FMath::Max(EnvelopeValue, EnvelopeData.MaxEnvelopeValue);

				// Hold the peak for PeakHoldFrames, then restart from the current envelope value
				if ((EnvelopeValue >= EnvelopeData.PeakValue) || (EnvelopeData.FramesPeakHeld >= PeakHoldFrames))
				{
					EnvelopeData.PeakValue = EnvelopeValue;
					EnvelopeData.FramesPeakHeld = 0;
				}
				else
				{
					EnvelopeData.FramesPeakHeld++;
				}

				// Report the block's highest held value, so the peak is never below the meter value
				EnvelopeData.MaxPeakValue = FMath::Max(EnvelopeData.PeakValue, EnvelopeData.MaxPeakValue);
			}
		}

		// Build the results data
		FMeterAnalyzerResults Results;

		FrameCounter += NumFrames;
		Results.TimeSec = static_cast<float>(FrameCounter) / SampleRate;

		for (int32 ChannelIndex = 0; ChannelIndex < NumChannels; ++ChannelIndex)
		{
			// Add clipping data
			FClippingData& ClippingData = ClippingDataPerChannel[ChannelIndex];

			Results.ClippingValues.Add(ClippingData.ClippingValue);
			Results.NumSamplesClipping.Add(ClippingData.NumSamplesClipping);

			// update sample count of the env data
			const FEnvelopeData& EnvData = EnvelopeDataPerChannel[ChannelIndex];

			Results.MeterValues.Add(EnvData.MaxEnvelopeValue);
			Results.PeakValues.Add(EnvData.MaxPeakValue);
		}

		return Results;
	}

	const FMeterAnalyzerSettings& FMeterAnalyzer::GetSettings() const
	{
		return Settings;
	}
}
