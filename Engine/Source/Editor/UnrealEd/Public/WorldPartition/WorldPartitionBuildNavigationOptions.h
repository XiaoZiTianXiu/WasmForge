// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "WorldPartitionBuildNavigationOptions.generated.h"

UCLASS()
class UWorldPartitionBuildNavigationOptions : public UObject
{
	GENERATED_BODY()

public:
	/** Use verbose logging. */
	UPROPERTY(EditAnywhere, Category = "Build Navigation")
	bool bVerbose = false;

	/** When enabled, delete all NavigationDataChunkActors instead of generating them. */
	UPROPERTY(EditAnywhere, Category = "Build Navigation")
	bool bCleanPackages = false;
};
