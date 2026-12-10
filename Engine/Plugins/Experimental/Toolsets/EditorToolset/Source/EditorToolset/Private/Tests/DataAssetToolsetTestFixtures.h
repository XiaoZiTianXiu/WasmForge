// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

#include "Engine/DataAsset.h"

#include "DataAssetToolsetTestFixtures.generated.h"

/** Small DataAsset subclass used by the DataAssetToolset spec's diff tests. */
UCLASS(MinimalAPI)
class UDataAssetToolsetTestAsset : public UDataAsset
{
	GENERATED_BODY()

public:
	UPROPERTY(BlueprintReadWrite, Category = "DataAssetToolsetTest")
	bool bFlag = false;

	UPROPERTY(BlueprintReadWrite, Category = "DataAssetToolsetTest")
	FString Description;
};

/** A second DataAsset subclass, with an unrelated property shape, used to exercise diff() across
 *  differing classes. */
UCLASS(MinimalAPI)
class UDataAssetToolsetTestOtherAsset : public UDataAsset
{
	GENERATED_BODY()

public:
	UPROPERTY(BlueprintReadWrite, Category = "DataAssetToolsetTest")
	int32 Count = 0;
};
