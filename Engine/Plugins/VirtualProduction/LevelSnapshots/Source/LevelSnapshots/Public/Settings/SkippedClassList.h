// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "UObject/SoftObjectPath.h"
#include "SkippedClassList.generated.h"

USTRUCT()
struct LEVELSNAPSHOTS_API FSkippedClassList
{
	GENERATED_BODY()

	/* These actor and component classes are skipped. */
	UPROPERTY(EditAnywhere, Category = "Level Snapshots")
	TSet<FSoftClassPath> SkippedClasses;
};