// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Containers/ArrayView.h"

#if WITH_EDITOR

namespace UE::DynamicWind
{
	struct FProjectedAreaFitResult
	{
		/** PSD shape, normalized to trace three (within float rounding). */
		FVector3f TensorDiagonal = FVector3f::ZeroVector;
		/** XY, XZ, YZ entries of the symmetric shape tensor. */
		FVector3f TensorOffDiagonal = FVector3f::ZeroVector;
		/** Predicted area is AreaScaleM2 * sqrt(Direction^T Shape Direction). */
		float AreaScaleM2 = 0.0f;
		/** Area-space residuals divided by the maximum measured area, including zero-area samples. */
		float RelativeRmsError = 0.0f;
		float MaxRelativeError = 0.0f;
		bool bIsValid = false;
	};

	/**
	 * Equally weighted fit of the existing square-root tensor response to unshielded areas in m^2.
	 * Directions are normalized internally. Rank-deficient sample sets and sheet tensors are allowed.
	 * Empty/mismatched arrays, nonfinite/negative areas, nonfinite/zero directions, all-zero areas,
	 * or a scale not representable as a positive finite float return an invalid, zeroed result.
	 */
	FProjectedAreaFitResult FitProjectedAreaTensor(
		TConstArrayView<FVector3f> Directions,
		TConstArrayView<double> AreasM2);

}

#endif // WITH_EDITOR
