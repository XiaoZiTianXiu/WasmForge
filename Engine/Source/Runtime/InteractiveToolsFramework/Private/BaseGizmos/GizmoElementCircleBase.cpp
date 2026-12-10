// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
 
#include "BaseGizmos/GizmoElementCircleBase.h"
#include "BaseGizmos/GizmoMath.h"
#include "BaseGizmos/GizmoViewContext.h"
#include "CircleTypes.h"
#include "Distance/DistRay3Segment3.h"
#include "FrameTypes.h"
#include "Materials/MaterialInterface.h"
#include "Math/Ray.h"
#include "PrimitiveDrawingUtils.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(GizmoElementCircleBase)

UGizmoElementCircleBase::FCircleHitRegion UGizmoElementCircleBase::MakeCircleHitRegion(
	const UGizmoViewContext* ViewContext, const FLineTraceTraversalState& InLineTraceState,
	double InLocalMinRadius, double InLocalMaxRadius)
{
	const double Scale = InLineTraceState.LocalToWorldTransform.GetScale3D().X;

	FCircleHitRegion Region;
	Region.WorldCenter = InLineTraceState.LocalToWorldTransform.GetLocation();

	const FVector WorldAxis0 = InLineTraceState.LocalToWorldTransform.TransformVectorNoScale(Axis0);
	const FVector WorldAxis1 = InLineTraceState.LocalToWorldTransform.TransformVectorNoScale(Axis1);
	Region.WorldNormal = WorldAxis0 ^ WorldAxis1;

	Region.MinWorldRadius = InLocalMinRadius * Scale;
	Region.MaxWorldRadius = InLocalMaxRadius * Scale;

	Region.bIsPartial = IsPartial(ViewContext, Region.WorldCenter, Region.WorldNormal);

	if (Region.bIsPartial)
	{
		// Matches the LineTrace implementations: the begin axis is Axis0 rotated by PartialStartAngle, and the
		// swept extent is measured from there. Note that RotateAngleAxis interprets its angle as degrees while
		// the extent below is in radians - that mismatch is pre-existing, and is reproduced rather than corrected
		// here so that this query agrees with hit testing.
		Region.WorldBeginAxis = WorldAxis0.RotateAngleAxis(PartialStartAngle, Region.WorldNormal).GetSafeNormal();
		Region.SweptAngleRad = PartialEndAngle - PartialStartAngle;
	}
	else
	{
		Region.WorldBeginAxis = WorldAxis0;
		Region.SweptAngleRad = UE_DOUBLE_TWO_PI;
	}

	return Region;
}

FVector UGizmoElementCircleBase::GetClosestPointInCircleHitRegionToRay(const FCircleHitRegion& InRegion, const FRay& Ray)
{
	// Express the region as a frame with Z along its normal and X along the axis its angles are measured from,
	// which is the convention both FCircle3d::GetPointFromAngleR and TFrame3::ToPlaneUV work in.
	const FVector Normal = InRegion.WorldNormal.GetSafeNormal();

	FVector PlaneX = InRegion.WorldBeginAxis - FVector::DotProduct(InRegion.WorldBeginAxis, Normal) * Normal;
	if (!PlaneX.Normalize())
	{
		FVector PlaneYUnused;
		GizmoMath::MakeNormalPlaneBasis(Normal, PlaneX, PlaneYUnused);
	}

	const UE::Geometry::FFrame3d RegionFrame(InRegion.WorldCenter, PlaneX, FVector::CrossProduct(Normal, PlaneX), Normal);

	const UE::Geometry::FCircle3d InnerCircle(RegionFrame, InRegion.MinWorldRadius);
	const UE::Geometry::FCircle3d OuterCircle(RegionFrame, InRegion.MaxWorldRadius);

	const bool bIsArea = (InRegion.MaxWorldRadius - InRegion.MinWorldRadius) > UE_DOUBLE_SMALL_NUMBER;

	// If the region has area and the ray passes through it, that intersection is by definition the closest point.
	FVector PlaneHitPoint = FVector::ZeroVector;
	if (bIsArea && RegionFrame.RayPlaneIntersection(Ray.Origin, Ray.Direction, 2, PlaneHitPoint))
	{
		const FVector2d HitUV = RegionFrame.ToPlaneUV(PlaneHitPoint, 2);
		const double HitRadius = HitUV.Length();

		bool bIsWithinRegion = (HitRadius >= InRegion.MinWorldRadius && HitRadius <= InRegion.MaxWorldRadius);

		if (bIsWithinRegion && InRegion.bIsPartial)
		{
			// The frame's X axis is the region's begin axis, so the in-plane angle is measured directly from it.
			double HitAngle = FMath::Atan2(HitUV.Y, HitUV.X);
			if (HitAngle < 0.0)
			{
				HitAngle += UE_DOUBLE_TWO_PI;
			}

			bIsWithinRegion = (HitAngle <= InRegion.SweptAngleRad);
		}

		if (bIsWithinRegion)
		{
			return PlaneHitPoint;
		}
	}

	// Otherwise the closest point lies on the region's boundary: the outer arc, the inner arc if the region is an
	// annulus, and the two radial edges if the region is a partial sector.

	FVector ClosestPoint = InRegion.WorldCenter;
	double ClosestDistance = TNumericLimits<double>::Max();

	auto ConsiderPoint = [&ClosestPoint, &ClosestDistance, &Ray](const FVector& InPoint)
	{
		const double Distance = FVector::Distance(InPoint, Ray.ClosestPoint(InPoint));
		if (Distance < ClosestDistance)
		{
			ClosestDistance = Distance;
			ClosestPoint = InPoint;
		}
	};

	auto ConsiderArc = [&ConsiderPoint, &InRegion, &Ray](const UE::Geometry::FCircle3d& InCircle)
	{
		if (InCircle.Radius > UE_DOUBLE_SMALL_NUMBER)
		{
			ConsiderPoint(GizmoMath::ClosestPointOnArcToRay(InCircle, 0.0, InRegion.SweptAngleRad, Ray));
		}
	};

	ConsiderArc(OuterCircle);

	if (bIsArea)
	{
		ConsiderArc(InnerCircle);

		if (InRegion.bIsPartial)
		{
			// A radial edge runs from the inner circle out to the outer circle at a fixed angle.
			auto ConsiderRadialEdgeAtAngle = [&ConsiderPoint, &InnerCircle, &OuterCircle, &Ray](const double InAngleRad)
			{
				const UE::Geometry::FSegment3d RadialEdge(
					InnerCircle.GetPointFromAngleR(InAngleRad),
					OuterCircle.GetPointFromAngleR(InAngleRad));

				UE::Geometry::TDistRay3Segment3<double> EdgeDistance(Ray, RadialEdge);
				EdgeDistance.ComputeResult();

				ConsiderPoint(EdgeDistance.SegmentClosestPoint);
			};

			ConsiderRadialEdgeAtAngle(0.0);
			ConsiderRadialEdgeAtAngle(InRegion.SweptAngleRad);
		}
	}

	return ClosestPoint;
}

double UGizmoElementCircleBase::GetCurrentRadius() const
{
	auto GetMultipliedRadius = [this](const float InMultiplier) -> float
	{
		return (Radius > UE_SMALL_NUMBER ? Radius * InMultiplier : InMultiplier);
	};

	return GetMultipliedRadius(RadiusMultiplier.GetValueForState(ElementInteractionState));
}

bool UGizmoElementCircleBase::IsPartial(const FSceneView* View, const FVector& InWorldCenter, const FVector& InWorldNormal)
{
	return IsPartial(InWorldCenter, InWorldNormal, View->ViewLocation, View->GetViewDirection(),
		View->IsPerspectiveProjection());
}

bool UGizmoElementCircleBase::IsPartial(const UGizmoViewContext* View, const FVector& InWorldCenter, const FVector& InWorldNormal)
{
	return IsPartial(InWorldCenter, InWorldNormal, View->ViewLocation, View->GetViewDirection(),
		View->IsPerspectiveProjection());
}

bool UGizmoElementCircleBase::IsPartial(const FVector& InWorldCenter, const FVector& InWorldNormal,
	const FVector& InViewLocation, const FVector& InViewDirection, const bool bIsPerspectiveProjection)
{
	switch (PartialType)
	{
		case EGizmoElementPartialType::None:
			return false;
		case EGizmoElementPartialType::Partial:
			return true;
		case EGizmoElementPartialType::PartialViewDependent:
		{
			FVector ViewToCircleBaseCenter(InViewDirection);
			if (bIsPerspectiveProjection)
			{
				ViewToCircleBaseCenter = (InWorldCenter - InViewLocation).GetSafeNormal();
			}
			const double DotP = FMath::Abs(FVector::DotProduct(InWorldNormal, ViewToCircleBaseCenter));
			return (DotP <= PartialViewDependentMaxCosTol);
		}
		default:
			break;
	}

	return false;
}

void UGizmoElementCircleBase::SetCenter(const FVector& InCenter)
{
	Center = InCenter;
}

FVector UGizmoElementCircleBase::GetCenter() const
{
	return Center;
}

void UGizmoElementCircleBase::SetAxis0(const FVector& InAxis0)
{
	SetAxisTangent(InAxis0);
}

void UGizmoElementCircleBase::SetAxisBitangent(const FVector& InAxisTangent)
{
	Axis0 = InAxisTangent.GetSafeNormal();
}

FVector UGizmoElementCircleBase::GetAxis0() const
{
	return Axis1;
}

FVector UGizmoElementCircleBase::GetAxisBitangent() const
{
	return Axis0;
}

void UGizmoElementCircleBase::SetAxis1(const FVector& InAxis1)
{
	SetAxisTangent(InAxis1);
}

void UGizmoElementCircleBase::SetAxisTangent(const FVector& InAxisBitangent)
{
	Axis1 = InAxisBitangent.GetSafeNormal();
}

FVector UGizmoElementCircleBase::GetAxis1() const
{
	return Axis0;
}

FVector UGizmoElementCircleBase::GetAxisTangent() const
{
	return Axis1;
}

void UGizmoElementCircleBase::SetRadius(double InRadius)
{
	Radius = InRadius;
}

double UGizmoElementCircleBase::GetRadius() const
{
	return Radius;
}

void UGizmoElementCircleBase::SetHoverRadiusMultiplier(double InHoverRadiusMultiplier)
{
	RadiusMultiplier.Hover = InHoverRadiusMultiplier;
}

double UGizmoElementCircleBase::GetHoverRadiusMultiplier() const
{
	return RadiusMultiplier.GetHoverValue();
}

void UGizmoElementCircleBase::SetInteractRadiusMultiplier(double InInteractRadiusMultiplier)
{
	RadiusMultiplier.Interact = InInteractRadiusMultiplier;
}

double UGizmoElementCircleBase::GetInteractRadiusMultiplier() const
{
	return RadiusMultiplier.GetInteractValue();
}

void UGizmoElementCircleBase::SetSelectRadiusMultiplier(double InSelectRadiusMultiplier)
{
	RadiusMultiplier.Select = InSelectRadiusMultiplier;
}

double UGizmoElementCircleBase::GetSelectRadiusMultiplier() const
{
	return RadiusMultiplier.GetSelectValue();
}

void UGizmoElementCircleBase::SetSubdueRadiusMultiplier(double InSubdueRadiusMultiplier)
{
	RadiusMultiplier.Subdue = InSubdueRadiusMultiplier;
}

double UGizmoElementCircleBase::GetSubdueRadiusMultiplier() const
{
	return RadiusMultiplier.GetSubdueValue();
}

void UGizmoElementCircleBase::SetNumSegments(int32 InNumSegments)
{
	NumSegments = InNumSegments;
}

int32 UGizmoElementCircleBase::GetNumSegments() const
{
	return NumSegments;
}

void UGizmoElementCircleBase::SetPartialType(EGizmoElementPartialType InPartialType)
{
	PartialType = InPartialType;
}

EGizmoElementPartialType UGizmoElementCircleBase::GetPartialType() const
{
	return PartialType;
}

void UGizmoElementCircleBase::SetPartialStartAngle(double InPartialStartAngle)
{
	if (ensure(FMath::IsFinite(InPartialStartAngle)))
	{
		PartialStartAngle = InPartialStartAngle;
	}
}

double UGizmoElementCircleBase::GetPartialStartAngle() const
{
	return PartialStartAngle;
}

void UGizmoElementCircleBase::SetPartialEndAngle(double InPartialEndAngle)
{
	if (ensure(FMath::IsFinite(InPartialEndAngle)))
	{
		PartialEndAngle = InPartialEndAngle;
	}
}

double UGizmoElementCircleBase::GetPartialEndAngle() const
{
	return PartialEndAngle;
}

void UGizmoElementCircleBase::SetPartialViewDependentMaxCosTol(double InPartialViewDependentMaxCosTol)
{
	PartialViewDependentMaxCosTol = InPartialViewDependentMaxCosTol;
}

double UGizmoElementCircleBase::GetPartialViewDependentMaxCosTol() const
{
	return PartialViewDependentMaxCosTol;
}
