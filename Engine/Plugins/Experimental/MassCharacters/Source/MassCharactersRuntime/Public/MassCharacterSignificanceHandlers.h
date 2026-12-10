// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "CoreMinimal.h"

#include "MassCharacterSignificanceHandlers.generated.h"

#define UE_API MASSCHARACTERSRUNTIME_API

/*
 * Defines the interface for calculating Pawn replication significance.
 * Significance varies between 0 and 1, with 1 being most significant.
 * GetReplicationSignificance will be called every frame for each handled Character entity.
 */
UCLASS(EditInlineNew, MinimalAPI, Abstract)
class UMassCharacterSignificanceHandler : public UObject
{
	GENERATED_BODY()

public:	

	virtual float GetReplicationSignificance(
		const FVector& ViewerLocation,
		const FVector& ViewerLookDirection,
		const FTransform& EntityTransform,
		float HorizontalAngularExtent = 0.f,
		float VerticalAngularExtent = 0.f) { return 1.0f; }
};

/*
 * Distance + look-direction significance.
 *
 * - Distance: linear ramp on squared distance, Inner..OuterRelevancyDistance (closer = higher).
 * - Angle: H/V split. Horizontal is the XY-plane yaw from the look direction; vertical is the
 *   pitch deviation from the look direction (tested in sin space). Each cone is widened by the
 *   entity's angular size at this distance (Hor/Vert extents passed in by the caller, scaled by
 *   AngularExtentScale), so close bodies subtend more of the cone. Camera fully vertical falls
 *   back to a single 3D-angle test using max(H, V) extent. Combined as HSig * VSig.
 * - Final = Lerp(DistanceSig, AngleSig, AngleWeight), with AngleWeight U-shaped around
 *   BaseAngleWeight: angle dominates near the crosshair (AngleSig ~ 1) or clearly outside the
 *   cone (AngleSig ~ 0); distance dominates mid-cone.
 */
UCLASS(EditInlineNew, MinimalAPI)
class UMassCharacterSignificanceDistanceAndLookDirectionHandler : public UMassCharacterSignificanceHandler
{
	GENERATED_BODY()

public:
	UPROPERTY(EditDefaultsOnly, Category = Significance)
	bool bConsiderDistance = true;

	// Pawns inside this distance will be considered to have highest relevancy
	UPROPERTY(EditDefaultsOnly, Category = Significance, meta = (EditConditionHides, EditCondition = bConsiderDistance))
	float InnerRelevancyDistance = 200.f;

	// Pawns outside this distance will be considered to have lowest relevancy
	UPROPERTY(EditDefaultsOnly, Category = Significance, meta = (EditConditionHides, EditCondition = bConsiderDistance))
	float OuterRelevancyDistance = 50000.f;
	
	UPROPERTY(EditDefaultsOnly, Category = Significance)
	bool bConsiderLookDirection = true;

	// Pawns with cone angle (from view center) smaller than this will be considered to have highest relevancy
	UPROPERTY(EditDefaultsOnly, Category = Significance, meta = (ClampMin = "0.0", ClampMax = "360.0", EditConditionHides, EditCondition = bConsiderLookDirection))
	float InnerRelevancyAngle = 3.f;

	// Pawns with cone angle (from view center) larger than this will be considered to have lowest relevancy
	UPROPERTY(EditDefaultsOnly, Category = Significance, meta = (ClampMin = "0.0", ClampMax = "360.0", EditConditionHides, EditCondition = bConsiderLookDirection))
	float OuterRelevancyAngle = 90.f;

	// Scale applied to body angular extents before cone widening. 1 = exact body shape, 0 = treat as point.
	UPROPERTY(EditDefaultsOnly, Category = Significance, meta = (ClampMin = "0.0", ClampMax = "1.0", EditConditionHides, EditCondition = bConsiderLookDirection))
	float AngularExtentScale = 0.7f;

	// Base weight for view angle influence (will be interpolated to 1 at both ends)
	UPROPERTY(EditDefaultsOnly, Category = Significance, meta = (ClampMin = "0.0", ClampMax = "1.0", EditConditionHides, EditCondition = "bConsiderDistance && bConsiderLookDirection"))
	float BaseAngleWeight = 0.3f;

	virtual float GetReplicationSignificance(
		const FVector& ViewerLocation,
		const FVector& ViewerLookDirection,
		const FTransform& EntityTransform,
		float HorizontalAngularExtent = 0.f,
		float VerticalAngularExtent = 0.f) override;

private:
	// Dirty-check: recomputes when InnerRelevancyAngle/OuterRelevancyAngle change
	float CachedInnerAngle = 0.f;
	float CachedOuterAngle = 180.f;

	// Precomputed sin/cos thresholds, calculated by EnsureAngleLookupsValid
	float CachedCosInnerAngle = 1.f;
	float CachedCosOuterAngle = -1.f;
	float CachedSinInnerAngle = 0.f;
	float CachedSinOuterAngle = 0.f;

	void EnsureAngleLookupsValid();
};

#undef UE_API