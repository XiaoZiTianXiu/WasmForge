// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "Containers/Array.h"
#include "Containers/UnrealString.h"
#include "Queries/AudioInsightsQueryTypes.h"
#include "UObject/ObjectMacros.h"

#include "AudioModulationInsightsQueryTypes.generated.h"

// Kind of modulator, as the Modulation dashboard shows it.
UENUM(BlueprintType)
enum class EAudioModulationInsightsModulatorType : uint8
{
	ControlBus,
	ControlBusMix,
	Generator,
	ParameterPatch
};

// Traced values of a modulator. IsBypassed is 1 while the modulator is bypassed and 0 otherwise. Control bus mixes trace no value of their own and report 0.
UENUM(BlueprintType)
enum class EAudioModulationInsightsModulatorParameter : uint8
{
	Value,
	IsBypassed
};

// Selects active modulators. Every non-empty field must match.
USTRUCT(BlueprintType)
struct FAudioModulationInsightsModulatorFilter : public FAudioInsightsQueryFilter
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadWrite, Category = "Audio Insights|Queries|Modulation")
	TArray<EAudioModulationInsightsModulatorType> ModulatorTypes;

	// Modulator ids, as returned in FAudioModulationInsightsModulator::ModulatorId and FAudioInsightsHistorySeries::Id.
	UPROPERTY(BlueprintReadWrite, Category = "Audio Insights|Queries|Modulation")
	TArray<int64> ModulatorIds;
};

// Latest values of one active modulator.
USTRUCT(BlueprintType)
struct FAudioModulationInsightsModulator
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "Audio Insights|Queries|Modulation")
	int64 ModulatorId = INDEX_NONE;

	UPROPERTY(BlueprintReadOnly, Category = "Audio Insights|Queries|Modulation")
	int64 DeviceId = INDEX_NONE;

	UPROPERTY(BlueprintReadOnly, Category = "Audio Insights|Queries|Modulation")
	FString AssetPath;

	UPROPERTY(BlueprintReadOnly, Category = "Audio Insights|Queries|Modulation")
	FString DisplayName;

	UPROPERTY(BlueprintReadOnly, Category = "Audio Insights|Queries|Modulation")
	EAudioModulationInsightsModulatorType ModulatorType = EAudioModulationInsightsModulatorType::ControlBus;

	// Always 0 for control bus mixes, which trace no value of their own.
	UPROPERTY(BlueprintReadOnly, Category = "Audio Insights|Queries|Modulation")
	float Value = 1.0f;

	UPROPERTY(BlueprintReadOnly, Category = "Audio Insights|Queries|Modulation")
	bool bIsBypassed = false;

	// Ids of the modulators feeding this one, e.g. the generators and mixes of a control bus. The same id can appear more than once.
	UPROPERTY(BlueprintReadOnly, Category = "Audio Insights|Queries|Modulation")
	TArray<int64> ContributingModulatorIds;

	// Values of the contributing modulators, in the order of ContributingModulatorIds.
	UPROPERTY(BlueprintReadOnly, Category = "Audio Insights|Queries|Modulation")
	TArray<float> ContributingModulatorValues;
};
