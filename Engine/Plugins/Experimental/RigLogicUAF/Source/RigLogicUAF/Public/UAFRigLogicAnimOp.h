// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "UAF/AnimOpCore/UAFAnimOp.h"
#include "RigLogicInstanceData.h"

#include "UAFRigLogicAnimOp.generated.h"

class FRigInstance;

/**
 * FUAFRigLogicAnimOp
 * An AnimOp that runs RigLogic on its input pose.
 * Consumes one input from the evaluation stack (the input pose/curves), runs the RigLogic evaluation pipeline, and pushes the modified result back.
 * Uses FRigLogicInstanceData from a pool for cached bone/driver mappings. The RigInstance is owned by this AnimOp (one per evaluation context).
 */
USTRUCT()
struct FUAFRigLogicAnimOp : public UE::UAF::FUAFAnimOp
{
	GENERATED_BODY()
	UAF_DECLARE_ANIMOP(FUAFRigLogicAnimOp)

	FUAFRigLogicAnimOp();

	// FUAFAnimOp impl
	virtual void EvaluateValues(UE::UAF::FUAFAnimOpValueEvaluator& Evaluator) override;

	static constexpr uint16 ATTR_COUNT_PER_JOINT = 10;

	/** Set the LOD threshold. LODs beyond this value skip RigLogic evaluation. INDEX_NONE = always evaluate. */
	void SetLODThreshold(int32 InLODThreshold) { LODThreshold = InLODThreshold; }

private:
	/** Lazy-init: Request instance data from the pool on first evaluation. Returns false if init failed. */
	bool InitFromPool(const UE::UAF::FUAFAnimOpValueEvaluator& Evaluator);

	/** The RigInstance for evaluation. Created and owned by this AnimOp. */
	TSharedPtr<FRigInstance> RigInstance;

	/** Pooled instance data containing cached DNA context and per-LOD bone/driver mappings. */
	TSharedPtr<UE::UAF::FRigLogicInstanceData> InstanceData;

	/** Max LOD level at which RigLogic is evaluated. INDEX_NONE = always evaluate. */
	int32 LODThreshold = INDEX_NONE;

	/** Whether we have initialized. */
	bool bInitialized = false;
};
