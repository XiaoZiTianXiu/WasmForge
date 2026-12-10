// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "EConstraintSelectionAutoMode.generated.h"

/**
 * Controls whether selecting a control in the viewport automatically fills one of the constraint's targets.
 */
UENUM()
enum class EControlRigEditor_ConstraintSelectionAutoMode : uint8
{
	/** No auto-fill: pick child and parent manually. */
	None,

	/** Each new selection becomes the new parent, and the previous parent becomes the new child. */
	Cycle,

	Count UMETA(Hidden)
};

namespace UE::ControlRigEditor
{
using EConstraintSelectionAutoMode = EControlRigEditor_ConstraintSelectionAutoMode;
}