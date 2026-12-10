// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "AudioSynesthesia.h"
#include "Meter.generated.h"

#define UE_API AUDIOSYNESTHESIA_API

class UMeterAnalyzer;

UENUM(BlueprintType)
enum class EMeterPeakType : uint8
{
	MeanSquared,
	RootMeanSquared,
	Peak,
	TruePeak,
	Count UMETA(Hidden)
};

/** UMeterSettings
 *
 * Settings for a UMeterAnalyzer.
 */
UCLASS(MinimalAPI, Blueprintable)
class UMeterSettings : public UAudioSynesthesiaSettings
{
	GENERATED_BODY()
public:

	UMeterSettings() {}

	/** Number of seconds between meter measurements */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = AudioAnalyzer, meta = (ClampMin = "0.01", ClampMax = "0.25"))
	float AnalysisPeriod = 0.01f;

	/**
	 * Meter envelope type. MeterAttackTime, MeterReleaseTime and bIsAnalog smooth the envelope in every mode, so Peak and
	 * TruePeak report the peak only with no attack. Setting PeakMode to Peak or TruePeak in the editor, or with
	 * set_editor_property, sets MeterAttackTime to 0 and bIsAnalog to false.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = AudioAnalyzer)
	EMeterPeakType PeakMode = EMeterPeakType::RootMeanSquared;

	/** Meter attack time, in milliseconds */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = AudioAnalyzer, meta = (ClampMin = "0"))
	int32 MeterAttackTime = 300;

	/** Meter release time, in milliseconds. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = AudioAnalyzer, meta = (ClampMin = "0"))
	int32 MeterReleaseTime = 300;

	/** Peak hold time, in milliseconds */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = AudioAnalyzer, meta = (ClampMin = "0"))
	int32 PeakHoldTime = 100;

	/** What volume threshold to throw clipping detection notifications. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = AudioAnalyzer, meta = (ClampMin = "0.0"))
	float ClippingThreshold = 1.0f;

	/**
	 * Analog response: the meter covers about 63% of a level change in the attack or release time. Digital (false)
	 * covers about 99%, so it falls back faster after a peak.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = AudioAnalyzer)
	bool bIsAnalog = true;

	/** Convert UMeterSettings to IAnalyzerSettings */
	UE_API TUniquePtr<Audio::IAnalyzerSettings> GetSettings(const int32 InSampleRate, const int32 InNumChannels) const;

#if WITH_EDITOR
	UE_API virtual FText GetAssetActionName() const override;

	UE_API virtual UClass* GetSupportedClass() const override;

	UE_API virtual void PostEditChangeProperty(FPropertyChangedEvent& PropertyChangedEvent) override;
#endif
};

/** The results of the meter analysis. */
USTRUCT(BlueprintType)
struct FMeterResults
{
	GENERATED_USTRUCT_BODY()

	// The time in seconds since analysis began of this meter analysis result
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = AudioAnalyzer)
	float TimeSeconds = 0.0f;

	// The meter (envelope) value, in dB. In overall results, the average of the channels' linear values, converted to dB.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = AudioAnalyzer)
	float MeterValue = 0.0f;

	// The peak-hold value, in dB. In overall results, the average of the channels' linear values, converted to dB.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = AudioAnalyzer)
	float PeakValue = 0.0f;

	// The number of samples in the period which were above the clipping threshold. Will be 0 if no clipping was detected.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = AudioAnalyzer)
	int32 NumSamplesClipping = 0;

	// The largest sample magnitude above the clipping threshold in the period, in dB. Only meaningful when NumSamplesClipping is above 0.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = AudioAnalyzer)
	float ClippingValue = 0.0f;
};

/** Delegate to receive all overall loudness results (time-stamped in an array) since last delegate call. Overall meter and peak values are averaged across channels. */
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FOnOverallMeterResults, const TArray<FMeterResults>&, MeterResults);

/** shadow delegate declaration for above */
DECLARE_MULTICAST_DELEGATE_TwoParams(FOnOverallMeterResultsNative, UMeterAnalyzer*, const TArray<FMeterResults>&);

/** Delegate to receive only the most recent overall meter results. Overall meter and peak values are averaged across channels. */
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FOnLatestOverallMeterResults, const FMeterResults&, LatestOverallMeterResults);

/** shadow delegate declaration for above */
DECLARE_MULTICAST_DELEGATE_TwoParams(FOnLatestOverallMeterResultsNative, UMeterAnalyzer*, const FMeterResults&);

/** Delegate to receive all meter results per channel (time-stamped in an array) since last delegate call. */
DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FOnPerChannelMeterResults, int32, ChannelIndex, const TArray<FMeterResults>&, MeterResults);

/** shadow delegate declaration for above */
DECLARE_MULTICAST_DELEGATE_ThreeParams(FOnPerChannelMeterResultsNative, UMeterAnalyzer*, int32, const TArray<FMeterResults>&);

/** Delegate to receive only the most recent overall meter result per channel. */
DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FOnLatestPerChannelMeterResults, int32, ChannelIndex, const FMeterResults&, LatestMeterResults);

/** shadow delegate declaration for above */
DECLARE_MULTICAST_DELEGATE_ThreeParams(FOnLatestPerChannelMeterResultsNative, UMeterAnalyzer*, int32, const FMeterResults&);

/** UMeterAnalyzer
 *
 * UMeterAnalyzer calculates the current amplitude of an
 * audio bus in real-time.
 */
UCLASS(MinimalAPI, Blueprintable)
class UMeterAnalyzer : public UAudioAnalyzer
{
	GENERATED_BODY()

public:

	UE_API UMeterAnalyzer();

	/** The settings for the meter audio analyzer.  */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = AudioAnalyzer)
	TObjectPtr<UMeterSettings> Settings;

	/**
	 * Delegate to receive all overall meter results since last delegate call.
	 * Overall meter and peak values are the average of the channels' linear values, converted to dB, so a signal in
	 * only one channel of a stereo pair reads 6 dB below that channel's own result. Overall clipping values are the
	 * maximum across channels. Use the per-channel results for the loudest channel.
	 */
	UPROPERTY(BlueprintAssignable)
	FOnOverallMeterResults OnOverallMeterResults;

	FOnOverallMeterResultsNative OnOverallMeterResultsNative;

	/** Delegate to receive all meter results, per-channel, since last delegate call. */
	UPROPERTY(BlueprintAssignable)
	FOnPerChannelMeterResults OnPerChannelMeterResults;

	FOnPerChannelMeterResultsNative OnPerChannelMeterResultsNative;

	/**
	 * Delegate to receive the latest overall meter results.
	 * Overall meter and peak values are the average of the channels' linear values, converted to dB, so a signal in
	 * only one channel of a stereo pair reads 6 dB below that channel's own result. Overall clipping values are the
	 * maximum across channels. Use the per-channel results for the loudest channel.
	 */
	UPROPERTY(BlueprintAssignable)
	FOnLatestOverallMeterResults OnLatestOverallMeterResults;

	FOnLatestOverallMeterResultsNative OnLatestOverallMeterResultsNative;

	/** Delegate to receive the latest per-channel meter results. */
	UPROPERTY(BlueprintAssignable)
	FOnLatestPerChannelMeterResults OnLatestPerChannelMeterResults;

	FOnLatestPerChannelMeterResultsNative OnLatestPerChannelMeterResultsNative;

	/** Convert UMeterSettings to IAnalyzerSettings */
	UE_API TUniquePtr<Audio::IAnalyzerSettings> GetSettings(const int32 InSampleRate, const int32 InNumChannels) const override;

	/** Broadcasts results to any delegates if hooked up. */
	UE_API void BroadcastResults() override;

protected:

	/** Return the name of the IAudioAnalyzerFactory associated with this UAudioAnalyzer */
	UE_API FName GetAnalyzerFactoryName() const override;
};

#undef UE_API
