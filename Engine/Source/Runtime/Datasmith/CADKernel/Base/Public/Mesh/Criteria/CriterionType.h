// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "Core/Types.h"

namespace UE::CADKernel
{
enum class ECriterion : uint8
{
	Size = 0,
	MaxSize = 1,
	MinSize = 2,
	Angle = 3,
	Sag = 4,
	CADCurvature = 5,
	None = 255
};
} // namespace UE::CADKernel
