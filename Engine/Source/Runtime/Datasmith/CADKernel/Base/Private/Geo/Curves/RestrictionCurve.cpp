// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Geo/Curves/RestrictionCurve.h"

namespace UE::CADKernel
{

void FRestrictionCurve::ExtendTo(const FVector2d& Point)
{
	Curve2D->ExtendTo(Point);
	EvaluateSurfacicPolyline(Polyline);
}

void FRestrictionCurve::Offset2D(const FVector2d& Offset)
{
	Curve2D->Offset(FVector(Offset, 0.));
	EvaluateSurfacicPolyline(Polyline);
}


#ifdef CADKERNEL_DEV
FInfoEntity& FRestrictionCurve::GetInfo(FInfoEntity& Info) const
{
	return FSurfacicCurve::GetInfo(Info)
		.Add(TEXT("2D polyline"), Polyline.Points2D)
		.Add(TEXT("3D polyline"), Polyline.Points3D);
}
#endif

}
