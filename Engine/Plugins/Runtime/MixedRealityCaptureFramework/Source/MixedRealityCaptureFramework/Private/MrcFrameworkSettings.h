// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "MrcFrameworkSettings.generated.h"

UCLASS(config=Engine)
class UMrcFrameworkSettings : public UObject
{
	GENERATED_UCLASS_BODY()

public:
	UPROPERTY(Config)
	FSoftObjectPath DefaulVideoSource;

	UPROPERTY(Config)
	FSoftObjectPath DefaultVideoProcessingMat;

	UPROPERTY(Config)
	FSoftObjectPath DefaultRenderTarget;

	UPROPERTY(Config)
	FSoftObjectPath DefaultDistortionDisplacementMap;

	UPROPERTY(Config)
	FSoftObjectPath DefaulGarbageMatteMesh;

	UPROPERTY(Config)
	FSoftObjectPath DefaulGarbageMatteMaterial;

	UPROPERTY(Config)
	FSoftObjectPath DefaulGarbageMatteTarget;
};
