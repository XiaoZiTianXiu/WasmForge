// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "BindableValue/UAFBindableTypes.h"
#include "UAF/AnimNodeCore/UAFModifierAnimNode.h"
#include "UAF/AnimNodeCore/UAFOverlayModifierAnimNode.h"
#include "UAF/AnimOpCore/UAFAnimOp.h"

#include "UAFModifyCurveNode.generated.h"

#define UE_API UAFANIMNODE_API

namespace UE::UAF
{
	class FPoseValueBundle;

	// How a curve modification combines with the input pose's curve value
	UENUM()
	enum class EUAFModifyCurveApplyMode : uint8
	{
		// Add the new value to the input curve value
		Add,

		// Scale the input curve value by the new value
		Scale,

		// Replace the input curve value with the new value
		Overwrite,
	};

	// A single named float curve modification
	USTRUCT()
	struct FUAFModifyCurveParameters
	{
		GENERATED_BODY()

		UPROPERTY(EditAnywhere, Category = Properties)
		FName CurveName;

		UPROPERTY(EditAnywhere, Category = Properties)
		FBindableFloat CurveValue = 0.0f;
	};

	// A curve modification with its bindables resolved, handed to the AnimOp each update
	USTRUCT()
	struct FUAFModifyCurveOpParameters
	{
		GENERATED_BODY()

		UPROPERTY(VisibleAnywhere, Category = Properties)
		FName CurveName;

		UPROPERTY(VisibleAnywhere, Category = Properties)
		float CurveValue = 0.0f;
	};

	/**
	 * FUAFModifyCurveNodeDesc
	 *
	 * Desc for a node that can write to a specific float curve value.
	 * Inherits the overlay settings, so the modification can fade in and out over the input pose.
	 */
	USTRUCT(DisplayName = "Modify Curve")
	struct FUAFModifyCurveNodeDesc : public FUAFOverlayModifierWeightDesc
	{
		GENERATED_BODY()

		// How the curve values combine with the input pose's curve values
		UPROPERTY(EditAnywhere, Category = Properties)
		FBindableEnum ApplyMode = FBindableEnum(EUAFModifyCurveApplyMode::Add);

		// The named float curves to modify
		UPROPERTY(EditAnywhere, Category = Properties)
		TArray<FUAFModifyCurveParameters> ModifyCurveParameters;

		// FUAFAnimNodeDesc impl
		UE_API virtual FUAFAnimNodePtr CreateInstance(FUAFAnimGraphUpdateContext& Context) const override;
	};

	/**
	 * FUAFModifyCurveAnimOp
	 *
	 * Modifies named float curves on the pose flowing through, read/written as unbound values so
	 * they reach downstream consumers, mirroring FUAFDecompressAnimSequenceAnimOp.
	 */
	USTRUCT()
	struct FUAFModifyCurveAnimOp : public FUAFAnimOp
	{
		GENERATED_BODY()
		UAF_DECLARE_ANIMOP(FUAFModifyCurveAnimOp)

		FUAFModifyCurveAnimOp();

		// FUAFAnimOp impl
		UE_API virtual void EvaluateValues(FUAFAnimOpValueEvaluator& Evaluator) override;

		// Returns the alpha to apply. Reads AlphaAttributeName off the pose when one is set.
		[[nodiscard]] UE_API float ResolveAlpha(const FPoseValueBundle& Pose) const;

		UPROPERTY()
		float Alpha = 1.0f;

		// Whether the alpha comes from AlphaAttributeName rather than from Alpha
		UPROPERTY()
		bool bUseAlphaAttribute = false;

		// Float attribute that drives the alpha. Read only when bUseAlphaAttribute is set.
		UPROPERTY()
		FName AlphaAttributeName;

		UPROPERTY()
		EUAFModifyCurveApplyMode ApplyMode = EUAFModifyCurveApplyMode::Add;

		UPROPERTY()
		TArray<FUAFModifyCurveOpParameters> ModifyCurveParameters;

	private:
		// Applies given curve operation, not yet considering alpha.
		static float ProcessCurveOperation(float CurrentValue, float NewValue, EUAFModifyCurveApplyMode InApplyMode);
	};

	/**
	 * FUAFModifyCurveNode
	 *
	 * Modifier that applies the configured curve modifications to its child's output pose.
	 * The node applies the overlay weight itself, scaling each curve write, so no pose
	 * duplicate/blend chain is needed for a per-curve alpha. See FUAFSteeringNode for the pattern.
	 */
	struct FUAFModifyCurveNode : public FUAFModifierAnimNode
	{
		UE_API FUAFModifyCurveNode(FUAFAnimGraphUpdateContext& Context, const FUAFModifyCurveNodeDesc& InData);

		// FUAFAnimNode impl
		UE_API virtual void PreUpdate(FUAFAnimGraphUpdateContext& Context) override;

#if UAF_TRACE_ENABLED
		UE_API virtual FString GetDebugName() const override;
		UE_API virtual UStruct* GetDebugStruct() const override;
#endif

	private:
		const FUAFModifyCurveNodeDesc& Data;

		FUAFModifyCurveAnimOp AnimOp;

		// Produces the weight the op applies to each curve write
		FUAFOverlayModifierWeight OverlayWeight;
	};
}

#undef UE_API
