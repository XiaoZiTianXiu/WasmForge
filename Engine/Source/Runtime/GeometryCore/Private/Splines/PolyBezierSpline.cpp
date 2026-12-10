// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Splines/PolyBezierSpline.h"
#include "HAL/IConsoleManager.h"

namespace UE::Geometry::Spline
{
	namespace Private
	{
		static bool bFindNearestUseSplineCulling = true;
		static FAutoConsoleVariableRef CVarFindNearestUseSplineCulling(
			TEXT("Spline.PolyBezier.FindNearestUseSplineCulling"),
			bFindNearestUseSplineCulling,
			TEXT("If enabled, FindNearest uses spline culling to optimize."),
			ECVF_Default);

		bool UseFindNearestUseSplineCulling()
		{
			return bFindNearestUseSplineCulling;
		}
	}
}

