// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "AnimGenOfflineTrajectoryGenerator.h"
#include "UObject/Object.h"
#include "AnimGenOfflineTrajectoryGeneratorTest.generated.h"

/** The properties a straight trajectory generator saved before the speed profile existed, to write data in that layout. */
UCLASS(Hidden, Transient)
class UAnimGenOfflineLegacyStraightTrajectoryData : public UObject
{
	GENERATED_BODY()

public:
	UPROPERTY()
	double ActorRotationOffset = 0.0;

	UPROPERTY()
	EAnimGenOfflineTrajectoryDirection Direction = EAnimGenOfflineTrajectoryDirection::Forward;

	UPROPERTY()
	EAnimGenOfflineTrajectoryMode Mode = EAnimGenOfflineTrajectoryMode::Duration;

	UPROPERTY()
	double Duration = 3.0;

	UPROPERTY()
	double Distance = 500.0;

	UPROPERTY()
	double StartSpeed = 0.0;

	UPROPERTY()
	double TargetSpeed = 138.889;

	UPROPERTY()
	double TransitionPoint = 50.0;
};

/** The properties a circular trajectory generator saved before the speed profile existed, to write data in that layout. */
UCLASS(Hidden, Transient)
class UAnimGenOfflineLegacyCircularTrajectoryData : public UObject
{
	GENERATED_BODY()

public:
	UPROPERTY()
	float Radius = 200.0f;

	UPROPERTY()
	float Degrees = 360.0f;

	UPROPERTY()
	float Velocity = 5.0f;

	UPROPERTY()
	float ActorRotationOffset = 90.0f;

	UPROPERTY()
	bool bAlignRotation = true;

	UPROPERTY()
	FAnimGenOfflineReductionSettings ReductionSettings = UE::AnimGenOffline::ReductionSettingsEnabled;
};
