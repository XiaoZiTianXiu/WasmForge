// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/ArrayView.h"
#include "CoreMinimal.h"

/**
 * XR/VR-specific math, e.g. eye frusta expressed as half-angle tangent bounds and
 * views derived from them. New XR math should be added here rather than duplicated
 * per plugin. Not for general-purpose math or API-dependent code such as device
 * queries — everything here stays pure and stateless.
 */
namespace UE::XRMath
{
	/** Tangents of the half angles bounding an off-axis view frustum, in UE view space (+X forward, +Y right, +Z up). */
	struct FFrustumTanBounds
	{
		float Left = 0.0f;
		float Right = 0.0f;
		float Down = 0.0f;
		float Up = 0.0f;
		bool bInitialized = false;

		/** Grows the bounds to contain the direction with the given horizontal/vertical tangents. Non-finite values are ignored. */
		void Expand(float TanH, float TanV);
	};

	/** One eye's pose and the signed tangents of its frustum half angles (left/down are typically negative). */
	struct FEyeFrustum
	{
		FVector Position = FVector::ZeroVector;
		FQuat Orientation = FQuat::Identity;
		float TanLeft = 0.0f;
		float TanRight = 0.0f;
		float TanUp = 0.0f;
		float TanDown = 0.0f;
	};

	/** A single pose + frustum pair conservatively containing a set of eye frusta. */
	struct FMonoscopicView
	{
		FTransform Pose = FTransform::Identity;

		/** Left uninitialized when no eye frustum contributed valid bounds. */
		FFrustumTanBounds TanBounds;
	};
	
	/** Recovers the frustum tangent bounds encoded in a projection matrix. Returns false if the matrix does not describe a finite frustum. */
	bool GetTanBoundsFromProjectionMatrix(const FMatrix& ProjectionMatrix, FFrustumTanBounds& OutBounds);

	/** Direction in view space through the frustum corner at unit forward distance with the given horizontal/vertical tangents. */
	FVector MakeEyeSpaceVector(float TanH, float TanV);

	/**
	 * Grows the bounds to contain the given view-space vector projected to unit forward distance.
	 * Returns false without touching the bounds if the vector is non-finite or does not point forward.
	 */
	bool ExpandTanBoundsFromVector(FFrustumTanBounds& InOutBounds, const FVector& Vector);

	/** Orientation looking along the summed eye forward directions, staying upright along the summed eye up directions. */
	FQuat MakeMonoscopicOrientation(const FVector& ForwardSum, const FVector& UpSum);

	/** Legacy monoscopic FOV combine: the per-axis extremes of the eye frustum tangents, anchored at zero, ignoring the eye poses. */
	XRBASE_API FFrustumTanBounds GetLegacyCombinedTanBounds(TConstArrayView<FEyeFrustum> Eyes);

	/**
	 * Build a conservative monoscopic view that contains the binocular view volume
	 * with a single pose + frustum pair. Eye poses may be in any common space; the
	 * resulting pose is in that same space.
	 *
	 * The intended behavior is:
	 * 1. Parallel symmetric eyes should be covered by a centered mono view whose
	 *    origin is moved back as needed, instead of reusing a left-eye origin.
	 * 2. The mono orientation depends only on the eye poses. If both eyes toe-out
	 *    or pitch down, the mono pose should follow that combined viewing direction
	 *    without being biased by asymmetric per-eye FOVs.
	 * 3. The mono frustum is recomputed in mono-pose space from the contained eye
	 *    frusta. It does not fall back to simply min/max-merging the original eye
	 *    FOV angles, because that loses the pose-space geometry that drives culling.
	 */
	XRBASE_API FMonoscopicView ComputeMonoscopicView(TConstArrayView<FEyeFrustum> Eyes);
}
