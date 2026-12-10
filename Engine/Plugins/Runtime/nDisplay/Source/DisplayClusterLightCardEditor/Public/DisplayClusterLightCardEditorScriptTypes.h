// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

#include "DisplayClusterLightCardEditorScriptTypes.generated.h"

/** Kind of an nDisplay light card actor, as created by the Light Card Editor's "Add Light Card", "Add Flag" and "Add UV Light Card". */
UENUM(BlueprintType)
enum class EDisplayClusterLightCardType : uint8
{
	LightCard,
	Flag,
	/** Positioned in UV space (uv_coordinates) instead of by latitude/longitude. */
	UVLightCard
};

/** Projection and orientation of the Light Card Editor view (toolbar "Perspective / Orthographic / Dome / UV" + ortho orientation). */
UENUM(BlueprintType)
enum class EDisplayClusterLightCardEditorProjection : uint8
{
	Perspective,
	Dome,
	UV,
	OrthographicFront,
	OrthographicBack,
	OrthographicLeft,
	OrthographicRight,
	OrthographicTop,
	OrthographicBottom
};

/** Light card label display settings (project-wide). */
USTRUCT(BlueprintType)
struct DISPLAYCLUSTERLIGHTCARDEDITOR_API FDisplayClusterLightCardLabelSettings
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "nDisplay")
	bool bVisible = false;

	/** Label size multiplier; must be > 0. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "nDisplay")
	float Scale = 1.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "nDisplay")
	bool bShowInEditor = true;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "nDisplay")
	bool bShowInGame = true;
};
