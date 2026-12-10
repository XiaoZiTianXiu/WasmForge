// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "UAF/AnimOpCore/UAFAnimOp.h"

#include "UAFExtrapolateTowardsPoseAnimOp.generated.h"

#define UE_API UAFANIMNODE_API

namespace UE::UAF
{
	USTRUCT()
	struct FUAFExtrapolateTowardsSettings
	{		
		GENERATED_BODY()

		/**
		 * The minimum extrapolation time of decay in seconds to use when extrapolating the animation. This will be used when the
		 * animation being transitioned is moving away from the animation being transitioned to.
		 */
		UPROPERTY(EditAnywhere, Category = Extrapolation, meta = (Min = "0.0", UIMin = "0.0", ForceUnits = "s"))
		float MinExtrapolationTime = 0.1f;

		/**
		 * The maximum extrapolation time of decay in seconds to use when extrapolating the animation. This will dictate the longest
		 * decay duration possible when the animation being transitioned from is moving towards the animation being transitioned to.
		 */
		UPROPERTY(EditAnywhere, Category = Extrapolation, meta = (Min = "0.0", UIMin = "0.0", ForceUnits = "s"))
		float MaxExtrapolationTime = 0.5f;

		/**
		 * The maximum velocity to allow for extrapolation of bone translations in centimeters per second. Smaller values
		 * may help prevent the pose breaking during blending but too small values can make the blend less smooth.
		 */
		UPROPERTY(EditAnywhere, Category = Extrapolation, meta = (Min = "0.0", UIMin = "0.0", ForceUnits = "cm/s"))
		float MaxTranslationVelocity = 500.0f;

		/**
		 * The maximum velocity to allow for extrapolation of bone rotations in degrees per second. Smaller values
		 * may help prevent the pose breaking during blending but too small values can make the blend less smooth.
		 */
		UPROPERTY(EditAnywhere, Category = Extrapolation, meta = (Min = "0.0", UIMin = "0.0", ForceUnits = "deg/s"))
		float MaxRotationVelocity = 360.0f;

		/**
		 * The maximum velocity to allow for extrapolation of bone scales. Smaller values may help prevent the pose
		 * breaking during blending but too small values can make the blend less smooth.
		 */
		UPROPERTY(EditAnywhere, Category = Extrapolation, meta = (Min = "0.0", UIMin = "0.0"))
		float MaxScaleVelocity = 4.0f;

		/** The threshold used to compute the extrapolation time for translations in cm. Increasing this will produce longer extrapolations. */
		UPROPERTY(EditAnywhere, Category = Extrapolation, meta = (Min = "0.0", UIMin = "0.0", ForceUnits = "cm"))
		float TranslationThreshold = 1.0f;

		/** The threshold used to compute the extrapolation time for rotations in degrees. Increasing this will produce longer extrapolations. */
		UPROPERTY(EditAnywhere, Category = Extrapolation, meta = (Min = "0.0", UIMin = "0.0", ForceUnits = "deg"))
		float RotationThreshold = 1.0f;

		/** The threshold used to compute the extrapolation time for scales. Increasing this will produce longer extrapolations. */
		UPROPERTY(EditAnywhere, Category = Extrapolation, meta = (Min = "0.0", UIMin = "0.0"))
		float ScaleThreshold = 0.01f;
	};

	/**
	 * FUAFExtrapolateTowardsPoseAnimOp
	 *
	 * An AnimOp that takes as input four poses - two snapshots from the source and 
	 * two snapshots from the target - and pushes onto the stack an adaptive extrapolation 
	 * of the source towards the target. This is used in dead-blending transitions.
	 * 
	 * It expects the pose stack to be as follows:
	 * 
	 *	Top 0: CurrTarget
	 *	    1: PrevTarget
	 *	    2: CurrSource
	 *	    3: PrevSource
	 * 
	 */
	USTRUCT()
	struct FUAFExtrapolateTowardsPoseAnimOp : public FUAFAnimOp
	{
		GENERATED_BODY()
		UAF_DECLARE_ANIMOP(FUAFExtrapolateTowardsPoseAnimOp)

		UE_API FUAFExtrapolateTowardsPoseAnimOp();

		// FUAFAnimOp impl
		UE_API virtual void EvaluateValues(FUAFAnimOpValueEvaluator& Evaluator) override;

		// Set the DeltaTime to use for the source pose velocity computation
		UE_API void SetPoseDeltaTime(float InPoseDeltaTime);

		// Set the Time to use for the extrapolation
		UE_API void SetExtrapolationTime(float InExtrapolationTime);

		// Set the Settings to use for the extrapolation
		UE_API void SetExtrapolationSettings(const FUAFExtrapolateTowardsSettings& InExtrapolationSettings);

	protected:

		// Delta Time which to extrapolate forward from the second source pose
		float ExtrapolationTime = 0.0f;

		// Delta Time between the pose snapshots for source and target
		float PoseDeltaTime = 0.0f;

		// Settings to use for the extrapolation
		FUAFExtrapolateTowardsSettings Settings;
	};
}

#undef UE_API
