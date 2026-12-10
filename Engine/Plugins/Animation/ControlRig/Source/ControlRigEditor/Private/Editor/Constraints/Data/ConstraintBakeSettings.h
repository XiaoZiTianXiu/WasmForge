// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "BakingAnimationKeySettings.h"
#include "ConstraintBakeSettings.generated.h"

/**
 * The settings the constraints editor's Bake button bakes with: the shared animation key settings plus the two choices
 * that are specific to baking a constraint.
 *
 * StartFrame / EndFrame are only meaningful when bCustomRange is set; they are hidden otherwise by
 * FConstraintBakeSettingsCustomization, which also puts the properties in a readable order. The EditCondition meta that
 * would normally express that cannot be used here, since it would have to sit on the inherited properties.
 */
USTRUCT()
struct FControlRig_ConstraintBakeSettings : public FBakingAnimationKeySettings
{
	GENERATED_BODY()

	/** Bake over an explicit frame range rather than the focused sequence's whole playback range. */
	UPROPERTY(EditAnywhere, Category = "Bake")
	bool bCustomRange = false;

	/** The constraint's effect lives in the baked keys, so leaving it in place would apply it twice. */
	UPROPERTY(EditAnywhere, Category = "Bake")
	bool bDeleteConstraintOnBake = true;
};
