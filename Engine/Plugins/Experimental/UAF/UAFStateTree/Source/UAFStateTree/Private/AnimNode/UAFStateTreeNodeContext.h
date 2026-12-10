// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "UAFStateTreeContext.h"
#include "UAFStateTreeNodeContext.generated.h"

namespace UE::UAF
{
	class FUAFAnimGraphUpdateContext;
}

class UUAFBlendProfile;

namespace UE::UAF::StateTree
{
class FUAFStateTreeNode;

USTRUCT()
struct FUAFStateTreeNodeContext : public FUAFStateTreeContext
{	
	GENERATED_BODY()
	
	FUAFStateTreeNodeContext() 
		: Context(nullptr), AnimNode(nullptr)
	{
	}

	FUAFStateTreeNodeContext(FUAFAnimGraphUpdateContext& InContext, FUAFStateTreeNode* InAnimNode)
		: Context(&InContext), AnimNode(InAnimNode)
	{
	}

	virtual bool PushAssetOntoBlendStack(FGraphAssetHandleConstView InAsset, const FAlphaBlendArgs& InBlendArguments, const UUAFBlendProfile* BlendProfile) const override;
    virtual void QueryPlaybackInfo(FPlaybackInfo& OutPlaybackInfo) const override;
	
	virtual bool StartAnimation(const FUAFAnimNodeDesc* NodeDesc, const FUAFTransitionDesc* TransitionDesc) const override;
	
	virtual FUAFAssetInstance* GetVariablesOwner() const override;
	virtual FUAFAnimGraphUpdateContext* GetUpdateContext() const override { return Context; }

	FUAFStateTreeNode* GetAnimNode() const
	{
		return AnimNode;
	}

private:

	FUAFAnimGraphUpdateContext* Context;
	FUAFStateTreeNode* AnimNode;
};

}
