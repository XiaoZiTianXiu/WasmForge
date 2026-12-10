// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "UObject/Object.h"
#include "AnimGenOfflineFrameData.h"
#include "AnimGenOfflineBoneMath.h"
#include "AnimGenOfflinePythonInterface.generated.h"

#define UE_API ANIMGENOFFLINERUNTIME_API

struct FReferenceSkeleton;

// Shared base for the per model Python bridge objects. Holds the common generation parameters and
// the frame data buffer, plus validation helpers. Leaf classes add their own Generate() event and
// model specific properties.
UCLASS(Abstract, MinimalAPI, Blueprintable)
class UAnimGenOfflinePythonInterface : public UObject
{
	GENERATED_BODY()

public:
	// Validate the Python supplied sizes. Logs and returns false on mismatch. Used instead of check()
	// so a Blueprint or Python caller cannot reach an out of bounds read in Shipping.
	UE_API static bool ValidateBoneArrays(int32 NumFrames, int32 InFrameRate,
	                                      const TArray<FString>& InBoneNames, const TArray<float>& PositionValues,
	                                      const TArray<float>& RotationValues);

	// Convert the string bone names from Python into FNames.
	static UE_API void StringsToBoneNames(const TArray<FString>& InBoneNames, TArray<FName>& OutBoneNames);

public:
	// The duration of the animation sequence to generate, in seconds.
	UPROPERTY(BlueprintReadWrite, Category = "AnimGenOffline")
	float Duration = 5.0f;

	// The authoritative number of frames to generate at the model frame rate, computed via exact
	// FFrameRate math so it matches the trajectory count. Prefer this over deriving from Duration.
	UPROPERTY(BlueprintReadWrite, Category = "AnimGenOffline")
	int32 NumFramesToGenerate = 0;

	// The random seed, useful to get different variations.
	UPROPERTY(BlueprintReadWrite, Category = "AnimGenOffline")
	int32 RandomSeed = 777;

	// Non-owning pointer to the caller's reference skeleton. The caller sets it before each generation
	// or sampling call and is responsible for clearing it afterward. Do not cache or use across calls.
	const FReferenceSkeleton* RefSkeleton = nullptr;

	// The frame data that SetBoneAnimationData writes into.
	FAnimGenOfflineFrameData FrameData;
};

#undef UE_API
