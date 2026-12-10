// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "AnimNextStateTreeTypes.h"

#include "UAF/UAFAssetData.h"
#include "UAF/AnimNodeCore/UAFAnimNodeDescEx.h"
#include "UAF/AnimNodeCore/UAFTransitionDesc.h"

#include "UAFAnimationTask.generated.h"

struct FUAFStateTreeContext;

USTRUCT()
struct UAFSTATETREE_API FUAFAnimationTaskInstanceData
{
	GENERATED_BODY()

	FUAFAnimationTaskInstanceData() = default;
	~FUAFAnimationTaskInstanceData() = default;
	FUAFAnimationTaskInstanceData(const FUAFAnimationTaskInstanceData&) = default;
	FUAFAnimationTaskInstanceData(FUAFAnimationTaskInstanceData&&) = default;
	FUAFAnimationTaskInstanceData& operator=(const FUAFAnimationTaskInstanceData&) = default;
	FUAFAnimationTaskInstanceData& operator=(FUAFAnimationTaskInstanceData&&) = default;
};

// Basic task pushing AnimationGraph onto blend stack
USTRUCT(meta = (DisplayName = "UAF Animation"))
struct UAFSTATETREE_API FUAFAnimationTask : public FAnimNextStateTreeTaskBase
{
	GENERATED_BODY()

	using FInstanceDataType = FUAFAnimationTaskInstanceData;
	
	// Animation Transition Blend settings to use by default when entering this node.
	UPROPERTY(EditAnywhere, NoClear, Category = AnimNode)
	TInstancedStruct<UE::UAF::FUAFTransitionDesc> DefaultTransitionBlend = UE::UAF::MakeDefaultTransitionDesc();
	
	// Anim Node to instantiate
	UPROPERTY(EditAnywhere, Category = AnimNode)
	UE::UAF::FUAFAnimNodeDescEx AnimNode;

	virtual bool Link(FStateTreeLinker& Linker) override;
protected:
	virtual const UStruct* GetInstanceDataType() const override { return FInstanceDataType::StaticStruct(); }
	virtual EStateTreeRunStatus EnterState(FStateTreeExecutionContext& Context, const FStateTreeTransitionResult& Transition) const override;
#if WITH_EDITOR
	virtual FText GetDescription(const FGuid& ID, FStateTreeDataView InstanceDataView, const IStateTreeBindingLookup& BindingLookup, EStateTreeNodeFormatting Formatting = EStateTreeNodeFormatting::Text) const override;
	virtual void GetObjectReferences(TArray<const UObject*>& OutReferencedObjects, const FStateTreeDataView InstanceDataView) const override;
#endif
	
	TStateTreeExternalDataHandle<FUAFStateTreeContext> UAFContextHandle;
};
