// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "Core/Types.h"
#include "Geo/GeoEnum.h"

namespace UE::CADKernel
{
struct FIsoCurvature
{
	double Min = HUGE_VALUE;
	double Max = 0;
};

struct FSurfaceCurvature
{
	FIsoCurvature Curvatures[2];

	constexpr const FIsoCurvature& operator[](const EIso& Iso) const
	{
		return Curvatures[Iso];
	}

	constexpr FIsoCurvature& operator[](const EIso& Iso)
	{
		return Curvatures[Iso];
	}
};

}
