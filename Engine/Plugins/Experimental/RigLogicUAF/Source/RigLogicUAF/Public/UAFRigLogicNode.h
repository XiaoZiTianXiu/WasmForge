// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "UAF/AnimNodeCore/UAFOverlayModifierAnimNode.h"
#include "UAFRigLogicAnimOp.h"

#include "UAFRigLogicNode.generated.h"

/**
 * FUAFRigLogicNodeDesc
 * Shared/serializable data for the RigLogic anim node.
 * Inherits the overlay settings, so RigLogic can fade in and out over its input pose.
 */
USTRUCT(DisplayName = "RigLogic")
struct FUAFRigLogicNodeDesc : public UE::UAF::FUAFOverlayModifierAnimNodeDesc
{
	GENERATED_BODY()

	/**
	 * Max LOD level at which RigLogic is evaluated.
	 * For example, threshold of 2 means evaluation happens for LOD 0, 1, and 2. LOD 3+ will skip RigLogic evaluation.
	 * Setting to -1 will always evaluate (no LOD cutoff).
	 */
	UPROPERTY(EditAnywhere, Category = RigLogic)
	int32 LODThreshold = INDEX_NONE;

	// FUAFAnimNodeData impl
	virtual UE::UAF::FUAFAnimNodePtr CreateInstance(UE::UAF::FUAFAnimGraphUpdateContext& Context) const override;
};

namespace UE::UAF
{
	/**
	 * FUAFRigLogicNode
	 * A modifier AnimNode that runs RigLogic on its input child's output pose.
	 */
	struct FUAFRigLogicNode : public FUAFOverlayModifierAnimNode
	{
		FUAFRigLogicNode(FUAFAnimGraphUpdateContext& Context, const FUAFRigLogicNodeDesc& InData, const FUAFAnimNodePtr& Child = nullptr);

#if UAF_TRACE_ENABLED
		virtual FString GetDebugName() const override;
		virtual UStruct* GetDebugStruct() const override;
#endif

	private:
		/** The AnimOp that performs the actual RigLogic evaluation. */
		FUAFRigLogicAnimOp RigLogicOp;
	};
} // namespace UE::UAF
