// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "HAL/Platform.h"

namespace UE::Doodle
{

enum class EGeometryEraseState : uint8
{
	None,

	/** Unerased geometry */
	Shown,

	/** Geometry affected by the erased area / path */
	Erased,

	Any,
};

/** Options for testing what overlaps a box. See ForEachOverlappingPrimitive. */
struct FGeometryOverlapOptions
{
	/** Erase state of the geometry that counts */
	EGeometryEraseState EraseState = EGeometryEraseState::Shown;
};

} // UE::Doodle
