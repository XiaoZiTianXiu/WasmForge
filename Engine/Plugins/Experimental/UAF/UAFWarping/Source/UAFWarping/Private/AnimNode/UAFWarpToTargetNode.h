// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "BindableValue/UAFBindableTypes.h"
#include "CoreMinimal.h"
#include "Module/UAFMeshTransformComponent.h"
#include "UAF/AnimNodeCore/IUAFNodeComponentCache.h"
#include "UAF/AnimNodeCore/UAFModifierAnimNode.h"
#include "UAF/AnimNodeCore/UAFModifierAnimNodeDesc.h"
#include "UAF/Attributes/TypedSetSchema.h"

#include "UAFWarpToTargetNode.generated.h"

namespace UE::UAF
{

USTRUCT()
struct FUAFWarpToTargetPostAnimOp : public FUAFAnimOp
{
	GENERATED_BODY()
	UAF_DECLARE_ANIMOP(FUAFWarpToTargetPostAnimOp)

	FUAFWarpToTargetPostAnimOp();

	virtual void EvaluateValues(FUAFAnimOpValueEvaluator& Evaluator) override;

	FTransform RootBoneTransform = FTransform::Identity;
	FTransform TargetRootBoneTransform = FTransform::Identity;
};

USTRUCT(DisplayName = "Warp To Target")
struct FUAFWarpToTargetNodeDesc : public FUAFModifierAnimNodeDesc
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, Category = Properties, meta = (ShowOnNode))
	FBindableTransform TargetRootBoneTransform;

	// FUAFAnimNodeData impl
	virtual FUAFAnimNodePtr CreateInstance(FUAFAnimGraphUpdateContext& Context) const override;
};

struct FUAFWarpToTargetNode : FUAFModifierAnimNode, IUAFNodeComponentCaches<FUAFMeshTransformComponent>
{
	FUAFWarpToTargetNode(FUAFAnimGraphUpdateContext& Context, const FUAFWarpToTargetNodeDesc& InData);

	virtual void PreUpdate(FUAFAnimGraphUpdateContext& Context) override;

#if UAF_TRACE_ENABLED
	virtual FString GetDebugName() const override;
	virtual UStruct* GetDebugStruct() const override;
#endif
private:
	FUAFWarpToTargetPostAnimOp PostAnimOp;
	const FUAFWarpToTargetNodeDesc& Data;
};

} // namespace UE::UAF