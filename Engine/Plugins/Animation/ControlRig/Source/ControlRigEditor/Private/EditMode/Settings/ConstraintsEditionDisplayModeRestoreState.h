// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Editor/Constraints/Data/ConstraintBakeSettings.h"
#include "Editor/Constraints/Data/EConstraintSelectionAutoMode.h"
#include "ConstraintsEditionDisplayModeRestoreState.generated.h"

/** Saves latent info for the constraints edition widget. */
USTRUCT()
struct FControlRig_ConstraintsEditionRestoreState
{
	GENERATED_BODY()

	/** The selection auto mode the user had set last. */
	UPROPERTY()
	EControlRigEditor_ConstraintSelectionAutoMode LastAutoMode = EControlRigEditor_ConstraintSelectionAutoMode::None;

	/** The bake settings the user last baked constraints with. */
	UPROPERTY()
	FControlRig_ConstraintBakeSettings BakeSettings;

	/** Fraction of the constraints edition widget's height the creation form took up last. */
	UPROPERTY()
	float CreationFormHeightFraction = 0.6f;

	/** Fraction of the constraints edition widget's height the active constraints list took up last. */
	UPROPERTY()
	float ConstraintListHeightFraction = 0.4f;
};