// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "UAF/AnimNodeCore/UAFAnimNode.h"
#include "UAF/AnimNodeCore/UAFAnimNodeDesc.h"
#include "StructUtils/InstancedStruct.h"
#include "UAF/AnimOpCore/UAFAnimOpArrayView.h"
#include "UAF/AnimOps/UAFRetargetMethodDesc.h"
#include "UAF/AnimOps/UAFUseExternalPoseAnimOp.h"
#include "UAF/ValueRuntime/ValueBundle.h"
#include "Variables/UAFInputVariableReference.h"

#include "UAFUseExternalPoseNode.generated.h"

#define UE_API UAFANIMNODE_API

class UUAFAttributeSchema;

namespace UE::UAF
{

/**
 * FUAFUseExternalPoseNodeDesc
 * Serializable data for the use external pose anim node.
 */
USTRUCT(DisplayName = "Use External Pose")
struct FUAFUseExternalPoseNodeDesc : public FUAFAnimNodeDesc
{
	GENERATED_BODY()

	/** The Input-scope variable to read the input pose from. */
	UPROPERTY(EditAnywhere, Category = Properties, meta = (AllowedType = FUAFValueBundle, ShowOnNode))
	FUAFInputVariableReference InputPose;

	/** The retarget method applied to the input pose. Unset means plain remapping. */
	UPROPERTY(EditAnywhere, Category = Properties, meta = (ExcludeBaseStruct, ShowOnNode))
	TInstancedStruct<FUAFRetargetMethodDesc> RetargetMethod;

	UE_API virtual FUAFAnimNodePtr CreateInstance(FUAFAnimGraphUpdateContext& Context) const override;
};

/**
 * FUAFUseExternalPoseNode
 * An AnimNode leaf that reads a FUAFValueBundle from a graph variable during PreUpdate and pushes it onto the evaluation stack via FUAFUseExternalPoseAnimOp.
 */
struct FUAFUseExternalPoseNode : public FUAFAnimNode
{
	UE_API FUAFUseExternalPoseNode(FUAFAnimGraphUpdateContext& Context, const FUAFUseExternalPoseNodeDesc& InData);

	// FUAFAnimNode interface
	virtual void* GetInterface(FUAFAnimNodeInterfaceId Id, FUAFAnimNodeVisitorStack& VisitorStack) override
	{
		return nullptr;
	}
	static void AddReferencedObjects(FUAFAnimNode* This, FReferenceCollector& Collector);
	UE_API virtual void PreUpdate(FUAFAnimGraphUpdateContext& Context) override;

#if UAF_TRACE_ENABLED
	UE_API virtual FString GetDebugName() const override;
	UE_API virtual UStruct* GetDebugStruct() const override;
#endif

private:
	/** Sets the chained retarget method op (nullptr means plain remapping) and refreshes the post-anim-op chain. */
	void ApplyRetargetMethodOp(TUniquePtr<FUAFRetargetAnimOp>&& Op);

	/** The AnimOp that pushes the cached bundle onto the eval stack. */
	FUAFUseExternalPoseAnimOp ExternalPoseOp;
	FUAFRemapExternalPoseAnimOp RemapPoseOp;

	// Keeps the provider alive while the ops borrow its pose data.
	FUAFValueBundle CachedInputBundle;

	// Keeps the source named set alive during evaluation.
	TObjectPtr<UUAFAttributeSchema> SourceSchema;

	/** The retarget method op created from the desc, nullptr means plain remapping. */
	TUniquePtr<FUAFRetargetAnimOp> RetargetMethodOp;

	/**
	 * The authored node desc, outlives this instance per the FUAFAnimNodeDesc contract.
	 * PreUpdate reads the input pose and the retarget method through it.
	 */
	const FUAFUseExternalPoseNodeDesc* NodeDesc = nullptr;

	/** Op chain storage when a retarget op is chained. */
	TArray<FUAFAnimOp*, TInlineAllocator<3>> PostAnimOps;
	FUAFAnimOpArrayView PostAnimOpsView;
};

} // namespace UE::UAF

#undef UE_API
