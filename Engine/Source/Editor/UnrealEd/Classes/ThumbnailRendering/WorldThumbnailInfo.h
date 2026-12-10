// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

/**
 * Thumbnail information for world assets
 */

#pragma once

#include "CoreMinimal.h"
#include "UObject/ObjectMacros.h"
#include "ThumbnailRendering/SceneThumbnailInfo.h"
#include "Camera/CameraTypes.h"
#include "WorldThumbnailInfo.generated.h"

UENUM()
namespace EOrthoThumbnailDirection
{
	enum Type : int
	{
		Top,
		Bottom,
		Left,
		Right,
		Front,
		Back
	};
}

UCLASS(MinimalAPI)
class UWorldThumbnailInfo : public USceneThumbnailInfo
{
	GENERATED_UCLASS_BODY()

	/** The type of projection to use */
	UPROPERTY(EditAnywhere, Category=Thumbnail)
	TEnumAsByte<ECameraProjectionMode::Type> CameraMode;

	/** The direction of the camera when in Orthographic CameraMode */
	UPROPERTY(EditAnywhere, Category=Thumbnail)
	TEnumAsByte<EOrthoThumbnailDirection::Type> OrthoDirection;
};
