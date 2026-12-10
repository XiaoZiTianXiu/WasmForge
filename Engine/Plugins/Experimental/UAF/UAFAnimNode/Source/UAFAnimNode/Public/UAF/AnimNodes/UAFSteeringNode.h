// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "BindableValue/UAFBindableTypes.h"
#include "Module/UAFMeshTransformComponent.h"
#include "UAF/AnimNodeCore/IUAFNodeComponentCache.h"
#include "UAF/AnimNodeCore/UAFModifierAnimNode.h"
#include "UAF/AnimNodeCore/UAFOverlayModifierAnimNode.h"
#include "UAF/AnimOps/UAFSteeringAnimOp.h"
#include "UAFSteeringNode.generated.h"

#define UE_API UAFANIMNODE_API

namespace UE::UAF
{

USTRUCT(DisplayName = "Steering")
struct FUAFSteeringNodeDesc : public FUAFOverlayModifierWeightDesc
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, Category = Properties, meta = (ShowOnNode))
	FBindableQuat TargetOrientation;

	// The number of seconds in the future before we should reach the TargetOrientation when play animations with no root motion rotation
	UPROPERTY(EditAnywhere, Category = Properties)
	FBindableFloat ProceduralTargetTime = 0.2f;

	// The number of seconds in the future before we should reach the TargetOrientation when playing animations with root motion rotation
	UPROPERTY(EditAnywhere, Category = Properties)
	FBindableFloat AnimatedTargetTime = 0.2f;

	UPROPERTY(EditAnywhere, Category = Properties)
	FBindableFloat RootMotionAngleThresholdDegrees = 1.0f;

	// Will clamp the scaling ratio applied to above this threashold. Any error remaining will be compensated for linearly (using ProceduralTargetTime)
	UPROPERTY(EditAnywhere, Category = Properties)
	FBindableFloat MinScaleRatio = 0.5f;

	// Will clamp the scaling ratio applied to below this threashold. Any error remaining will be compensated for linearly (using ProceduralTargetTime)
	UPROPERTY(EditAnywhere, Category = Properties)
	FBindableFloat MaxScaleRatio = 1.5f;

	// below this movement speed (based on the root motion in the animation) disable steering coming from the additive spring based correction
	UPROPERTY(EditAnywhere, Category = Properties)
	FBindableFloat DisableAdditiveBelowSpeed = -1.0f;

	// below this movement speed (based on the root motion in the animation) disable steering completely (both scaling and additive)
	UPROPERTY(EditAnywhere, Category = Properties)
	FBindableFloat DisableSteeringBelowSpeed = 1.0f;

	// FUAFTransitionNodeData impl
	virtual FUAFAnimNodePtr CreateInstance(FUAFAnimGraphUpdateContext& Context) const override;
};

class FUAFSteeringNode : public FUAFModifierAnimNode, public IUAFNodeComponentCaches<FUAFMeshTransformComponent>
{
public:
	UE_API FUAFSteeringNode(FUAFAnimGraphUpdateContext& Context, const FUAFSteeringNodeDesc& InData, const FUAFAnimNodePtr& Child = nullptr);

	virtual void PreUpdate(FUAFAnimGraphUpdateContext& Context) override;
	virtual void PostUpdate(FUAFAnimGraphUpdateContext& Context) override;

#if UAF_TRACE_ENABLED
	virtual FString GetDebugName() const override;
	virtual UStruct* GetDebugStruct() const override;
#endif

protected:
	const FUAFSteeringNodeDesc& Data;

#if UE_UAF_ENABLE_ANIM_NODE_INTERFACE_CACHING
	TUAFAnimNodeInterfaceCache<IUAFRootMotionProvider> CachedRootMotionProviderInterface;
	TUAFAnimNodeInterfaceCache<IUAFAnimNodeTimeline> CachedTimelineInterface;
#endif

	FUAFSteeringAnimOp SteeringAnimOp;

	FUAFOverlayModifierWeight OverlayWeight;
};
}

#undef UE_API