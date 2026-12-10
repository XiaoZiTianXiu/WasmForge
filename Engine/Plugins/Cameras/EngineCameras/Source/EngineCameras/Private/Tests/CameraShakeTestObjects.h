// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Shakes/SimpleCameraShakePattern.h"
#include "CameraShakeTestObjects.generated.h"

template<typename T>
struct FTestCameraShakeAndPattern
{
	UCameraShakeBase* Shake = nullptr;
	T* Pattern = nullptr;
};

UCLASS(NotBlueprintable, HideDropdown)
class UTestCameraShake : public UCameraShakeBase
{
public:
	GENERATED_BODY()

	template<typename T>
	static FTestCameraShakeAndPattern<T> CreateWithPattern()
	{
		UTestCameraShake* Shake = NewObject<UTestCameraShake>();
		return FTestCameraShakeAndPattern<T> { Shake, Shake->ChangeRootShakePattern<T>() };
	}
};

UCLASS(NotBlueprintable, HideDropdown)
class UConstantCameraShakePattern : public USimpleCameraShakePattern
{
public:

	GENERATED_BODY()

	UConstantCameraShakePattern(const FObjectInitializer& ObjectInitializer);

	UPROPERTY()
	FVector LocationOffset;

	UPROPERTY()
	FRotator RotationOffset;

private:
	virtual void UpdateShakePatternImpl(const FCameraShakePatternUpdateParams& Params, FCameraShakePatternUpdateResult& OutResult) override;
};

