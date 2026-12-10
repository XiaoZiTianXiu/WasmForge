// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "HAL/Platform.h"
#include "Misc/EnumClassFlags.h"

namespace UE::CurveEditorTools
{
/** Describes how keys are supposed to be snapped when using the lattice tool. */
enum class EKeyMoveMode : uint8
{
	/** Mouse is unlocked, i.e can move freely in 2D space. */
	Unrestricted,
	
	/** Do not move the keys in X direction. E.g. when user has shift pressed and is moving up / down (in y direction). */
	IgnoreX,
	/** Do not move the keys in Y direction. E.g. when user has shift pressed and is moving left / right (in x direction). */
	IgnoreY,

	IgnoreAll = IgnoreY | IgnoreX
};
ENUM_CLASS_FLAGS(EKeyMoveMode);
}