// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "DSP/EnvelopeFollower.h"

#define UE_API AUDIOSYNESTHESIACORE_API

namespace Audio
{
	struct FMeterAnalyzerSettings
	{	
		// Envelope follower mode
		EPeakMode::Type MeterPeakMode = EPeakMode::RootMeanSquared;

		// Envelope follower attack time in milliseconds
		int32 MeterAttackTime = 300;

		// Envelope follower release time in milliseconds
		int32 MeterReleaseTime = 300;
		
		// Peak detector hold time in milliseconds
		int32 PeakHoldTime = 100;

		// The volume threshold to detect clipping
		float ClippingThreshold = 1.0f;

		bool bIsAnalog = true;
	};

	// Per-channel analyzer results
	struct FMeterAnalyzerResults
	{
		float TimeSec = 0.0f;
		TArray<float> MeterValues;
		TArray<float> PeakValues;
		TArray<float> ClippingValues;
		TArray<int32> NumSamplesClipping;
	};

	class FMeterAnalyzer
	{
	public:

		/** Construct analyzer */
		UE_API FMeterAnalyzer(float InSampleRate, int32 NumChannels, const FMeterAnalyzerSettings& InSettings);

		/**
		 * Calculate the meter results for the input samples.  Will return the current meter and the current peak value of the analyzer.
		 */
		UE_API FMeterAnalyzerResults ProcessAudio(TArrayView<const float> InSampleView);

		/**
		 * Return const reference to settings used inside this analyzer.
		 */
		UE_API const FMeterAnalyzerSettings& GetSettings() const;

	protected:
		// Envelope follower per channel
		FEnvelopeFollower EnvelopeFollower;
		FAlignedFloatBuffer EnvelopeBuffer;

		// Per-channel clipping data
		struct FClippingData
		{
			// How many samples we've been clipping
			int32 NumSamplesClipping = 0;
			float ClippingValue = 0.0f;
		};
		TArray<FClippingData> ClippingDataPerChannel;

		// State to track the peak data
		struct FEnvelopeData
		{
			float MaxEnvelopeValue = 0.f;

			// Highest held peak in the current block, which is what gets reported
			float MaxPeakValue = 0.f;

			// Held peak, and how many frames it has been held for
			float PeakValue = 0.0f;
			int32 FramesPeakHeld = 0;
		};
		// Per-channel peak data
		TArray<FEnvelopeData> EnvelopeDataPerChannel;


		FMeterAnalyzerSettings Settings;
		float SampleRate = 0.0f;
		int32 NumChannels = 0;
		int32 PeakHoldFrames = 0;
		int64 FrameCounter = 0;
	};
}

#undef UE_API
