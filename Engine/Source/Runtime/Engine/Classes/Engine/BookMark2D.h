// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "BookmarkBase.h"
#include "BookMark2D.generated.h"

USTRUCT()
struct FBookmark2DJumpToSettings
{
	GENERATED_BODY()
};

/**
 * Simple class to store 2D camera information.
 */
UCLASS(hidecategories=Object, MinimalAPI)
class UBookMark2D : public UBookmarkBase
{
	GENERATED_UCLASS_BODY()

	/** Zoom of the camera */
	UPROPERTY(EditAnywhere, Category=BookMark2D)
	float Zoom2D;

	/** Location of the camera */
	UPROPERTY(EditAnywhere, Category=BookMark2D)
	FIntPoint Location;
};
