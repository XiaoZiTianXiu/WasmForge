// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MassCharacterSignificanceHandlers.h"

void UMassCharacterSignificanceDistanceAndLookDirectionHandler::EnsureAngleLookupsValid()
{
	if (CachedInnerAngle != InnerRelevancyAngle || CachedOuterAngle != OuterRelevancyAngle)
	{
		CachedInnerAngle = InnerRelevancyAngle;
		CachedOuterAngle = OuterRelevancyAngle;
		const float InnerRad = FMath::DegreesToRadians(InnerRelevancyAngle);
		const float OuterRad = FMath::DegreesToRadians(OuterRelevancyAngle);
		CachedCosInnerAngle = FMath::Cos(InnerRad);
		CachedCosOuterAngle = FMath::Cos(OuterRad);
		CachedSinInnerAngle = FMath::Sin(InnerRad);
		CachedSinOuterAngle = FMath::Sin(OuterRad);
	}
}

float UMassCharacterSignificanceDistanceAndLookDirectionHandler::GetReplicationSignificance(
	const FVector& ViewerLocation,
	const FVector& ViewerLookDirection,
	const FTransform& EntityTransform,
	float HorizontalAngularExtent,
	float VerticalAngularExtent)
{
	check(IsInGameThread());

	const FVector EntityLocation = EntityTransform.GetLocation();

	float DistanceSignificance = 1.f;
	if (bConsiderDistance)
	{
		const double DistToViewerSquared = FVector::DistSquared(ViewerLocation, EntityLocation);
		DistanceSignificance = FMath::GetRangePct(InnerRelevancyDistance * InnerRelevancyDistance, OuterRelevancyDistance * OuterRelevancyDistance, DistToViewerSquared);
		DistanceSignificance = 1.f - FMath::Clamp(DistanceSignificance, 0.f, 1.f);
	}

	if (!bConsiderLookDirection)
	{
		return DistanceSignificance;
	}

	EnsureAngleLookupsValid();

	HorizontalAngularExtent *= AngularExtentScale;
	VerticalAngularExtent *= AngularExtentScale;

	// HSig and VSig default to 1 (entity at viewer location); they're overwritten below.
	float HSig = 1.f;
	float VSig = 1.f;

	const FVector ViewerToEntity = EntityLocation - ViewerLocation;
	if (!ViewerToEntity.IsNearlyZero())
	{
		const float Distance = ViewerToEntity.Size();
		const FVector ToEntityDir = ViewerToEntity / Distance;
		checkSlow(ViewerLookDirection.IsNormalized());

		// Build viewer-local "up" axis: world-up projected perpendicular to look direction.
		// Length squared of that projection equals 1 - LookDir.Z^2.
		const float LookZ = ViewerLookDirection.Z;
		const float LookHorizSq = 1.f - LookZ * LookZ;

		if (LookHorizSq > UE_KINDA_SMALL_NUMBER)
		{
			// Horizontal significance: angle in the XY plane between LookDir's horizontal and
			// ToEntity's horizontal, widened by atan(HorizontalAngularExtent / Distance).
			const float ToEntityHorizSq = ToEntityDir.X * ToEntityDir.X + ToEntityDir.Y * ToEntityDir.Y;
			if (ToEntityHorizSq > UE_KINDA_SMALL_NUMBER)
			{
				const float HorizDot = ViewerLookDirection.X * ToEntityDir.X + ViewerLookDirection.Y * ToEntityDir.Y;
				const float HorizCos = FMath::Clamp(HorizDot * FMath::InvSqrt(LookHorizSq * ToEntityHorizSq), -1.f, 1.f);

				const float SinHExtent = FMath::Clamp(HorizontalAngularExtent / Distance, 0.f, 1.f);
				const float CosHExtent = FMath::Sqrt(1.f - SinHExtent * SinHExtent);
				const float EffectiveCosInner = CachedCosInnerAngle * CosHExtent - CachedSinInnerAngle * SinHExtent;
				const float EffectiveCosOuter = CachedCosOuterAngle * CosHExtent - CachedSinOuterAngle * SinHExtent;

				HSig = FMath::Clamp(FMath::GetRangePct(EffectiveCosOuter, EffectiveCosInner, HorizCos), 0.f, 1.f);
			}

			// Vertical significance: pitch deviation from the look direction, widened by
			// atan(VerticalAngularExtent / Distance). Tested in sin space.
			const float LookHoriz = FMath::Sqrt(LookHorizSq);
			const FVector ViewerUp = (FVector::UpVector - ViewerLookDirection * LookZ) / LookHoriz;
			const float VertSinAbs = FMath::Abs(FVector::DotProduct(ToEntityDir, ViewerUp));

			const float SinVExtent = FMath::Clamp(VerticalAngularExtent / Distance, 0.f, 1.f);
			const float CosVExtent = FMath::Sqrt(1.f - SinVExtent * SinVExtent);
			const float EffectiveSinInner = CachedSinInnerAngle * CosVExtent + CachedCosInnerAngle * SinVExtent;
			const float EffectiveSinOuter = CachedSinOuterAngle * CosVExtent + CachedCosOuterAngle * SinVExtent;

			VSig = 1.f - FMath::Clamp(FMath::GetRangePct(EffectiveSinInner, EffectiveSinOuter, VertSinAbs), 0.f, 1.f);
		}
		else
		{
			// Look direction is along world Z (camera fully vertical). The H/V split is
			// degenerate; fall back to a single 3D-angle test so a behind-/side- entity
			// doesn't get max significance just because the camera is pitched 90 degrees.
			const float CosAngle = FMath::Clamp(ViewerLookDirection | ToEntityDir, -1.f, 1.f);
			const float MaxExtent = FMath::Max(HorizontalAngularExtent, VerticalAngularExtent);
			const float SinExtent = FMath::Clamp(MaxExtent / Distance, 0.f, 1.f);
			const float CosExtent = FMath::Sqrt(1.f - SinExtent * SinExtent);
			const float EffectiveCosInner = CachedCosInnerAngle * CosExtent - CachedSinInnerAngle * SinExtent;
			const float EffectiveCosOuter = CachedCosOuterAngle * CosExtent - CachedSinOuterAngle * SinExtent;

			HSig = FMath::Clamp(FMath::GetRangePct(EffectiveCosOuter, EffectiveCosInner, CosAngle), 0.f, 1.f);
			// VSig stays at 1; AngleSig = HSig * VSig = HSig in this branch.
		}
	}

	const float AngleSignificance = HSig * VSig;

	// Angle has more weight when very small (close to crosshair) or very large (outside view area).
	const float AngleWeight = BaseAngleWeight + (1.f - BaseAngleWeight) * FMath::Square((AngleSignificance - 0.5f) / 0.5f);

	return FMath::Lerp(DistanceSignificance, AngleSignificance, AngleWeight);
}
