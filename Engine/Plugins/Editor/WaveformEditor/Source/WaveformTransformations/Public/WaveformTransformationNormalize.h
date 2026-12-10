// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "IWaveformTransformation.h"
#include "UObject/Object.h"
#include "WaveformTransformationNormalize.generated.h"

#define UE_API WAVEFORMTRANSFORMATIONS_API

UENUM(meta = (PythonType))
enum class ENormalizationMode : uint8
{
	Peak,
	RMS,
	DWeightedLoudness,
	COUNT UMETA(Hidden)
};

class FWaveTransformationNormalize : public Audio::IWaveTransformation
{
public:
	UE_API FWaveTransformationNormalize(float InTarget, float InMaxGain, ENormalizationMode InMode);

	UE_API virtual void ProcessAudio(Audio::FWaveformTransformationWaveInfo& InOutWaveInfo) const override;

private:
	float Target = 0.f;
	float MaxGain = 0.f;
	ENormalizationMode Mode = ENormalizationMode::Peak;
};

UCLASS(MinimalAPI, meta = (PythonType))
class UWaveformTransformationNormalize final : public UWaveformTransformationBase
{
	GENERATED_BODY()

	// Target maximum volume for this soundwave, in decibels
	UPROPERTY(EditAnywhere, Category="Normalization", meta=(ClampMax = 0.0))
	float Target = 0.f;

	// Will not apply more gain than this, even if the sound is very quiet
	UPROPERTY(EditAnywhere, Category="Normalization", meta=(ClampMin = 0.0))
	float MaxGain = 0.f;

	// what type of analysis to run to find the peak value
	UPROPERTY(EditAnywhere, Category="Normalization")
	ENormalizationMode Mode;
	
public:
	UE_API virtual Audio::FTransformationPtr CreateTransformation() const override;
	virtual constexpr Audio::ETransformationPriority GetTransformationPriority() const { return Audio::ETransformationPriority::Low; }

#if WITH_EDITOR
	UE_API virtual FString GetTransformationHash() const override;
#endif // WITH_EDITOR

};

#undef UE_API
