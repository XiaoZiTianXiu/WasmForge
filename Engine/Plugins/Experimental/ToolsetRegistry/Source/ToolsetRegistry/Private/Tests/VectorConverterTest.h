// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Math/Vector.h"

#include "VectorConverterTest.generated.h"

USTRUCT(BlueprintType)
struct FVectorConverterTest
{
	GENERATED_BODY()
public:
	UPROPERTY(meta = (Spatial))
	FVector SpatialVector = FVector::ZeroVector;

	UPROPERTY(meta = (SpatialScale))
	FVector SpatialScaleVector = FVector::ZeroVector;

	UPROPERTY()
	FVector PlainVector = FVector::ZeroVector;
};

UCLASS()
class UVectorConverterFunctionTest : public UObject
{
	GENERATED_BODY()
public:
	// Untagged on purpose: exercises the UFunction-owned auto-detection in
	// VectorConverter.cpp, not the meta=(Spatial) tag.
	/**
	 * @param Position World-space destination for testing.
	 */
	UFUNCTION()
	static FVector FunctionWithVectorParamAndReturn(FVector Position) { return Position; }
};
