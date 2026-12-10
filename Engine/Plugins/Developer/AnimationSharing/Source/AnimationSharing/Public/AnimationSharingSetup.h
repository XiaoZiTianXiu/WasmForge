// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "AnimationSharingTypes.h"

#include "AnimationSharingSetup.generated.h"

/**
 * The Animation Sharing Setup asset contains all the information that will be shared across the specified Actors
 */
UCLASS(MinimalAPI, hidecategories = Object, Blueprintable, config = Engine)
class UAnimationSharingSetup : public UObject
{
	GENERATED_UCLASS_BODY()
public:

	UPROPERTY(EditAnywhere, config, Category = AnimationSharing)
	TArray<FPerSkeletonAnimationSharingSetup> SkeletonSetups;

	UPROPERTY(EditAnywhere, config, Category = AnimationSharing)
	FAnimationSharingScalability ScalabilitySettings;
};
