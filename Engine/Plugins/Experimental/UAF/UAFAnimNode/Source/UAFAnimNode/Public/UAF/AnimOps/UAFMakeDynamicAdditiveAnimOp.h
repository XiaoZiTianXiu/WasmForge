// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "UAF/AnimOpCore/UAFAnimOp.h"

#include "UAFMakeDynamicAdditiveAnimOp.generated.h"

#define UE_API UAFANIMNODE_API

namespace UE::UAF
{
	class FUAFAnimOpValueEvaluator;

	// The space a dynamic additive delta is computed in.
	UENUM()
	enum class EUAFAdditiveSpace : uint8
	{
		// Full local space delta.
		Local UMETA(DisplayName = "Local Space"),
		// Rotations relative to the owning component, translation and scale stay in local space.
		Mesh UMETA(DisplayName = "Mesh Space"),
		// Rotations relative to the root bone, translation and scale stay in local space.
		// The additive follows any root rotation (yaw and tilt, e.g. on slopes) and never modifies the root bone when applied.
		Root UMETA(DisplayName = "Root Space"),
	};

	// Anim Op to generate an additive animation from Base and Source poses.
	// The output is (Source - Base) from the stack.
	USTRUCT()
	struct FUAFMakeDynamicAdditiveAnimOp : public FUAFAnimOp
	{
		GENERATED_BODY()
		UAF_DECLARE_ANIMOP(FUAFMakeDynamicAdditiveAnimOp)

	public:
		UE_API FUAFMakeDynamicAdditiveAnimOp();

		// FUAFAnimOp impl
		UE_API virtual void EvaluateValues(FUAFAnimOpValueEvaluator& Evaluator) override;

		UE_API void SetAdditiveSpace(EUAFAdditiveSpace InAdditiveSpace);

	private:

		// The space to compute the additive delta in.
		UPROPERTY(VisibleAnywhere, Category = Properties)
		EUAFAdditiveSpace AdditiveSpace = EUAFAdditiveSpace::Local;
	};
}

#undef UE_API
