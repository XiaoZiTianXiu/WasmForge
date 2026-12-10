// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "UAF/UAFAssetData.h"

#include "UAFStateTreeContext.generated.h"

namespace UE::UAF
{
	class FUAFAnimGraphUpdateContext;
	struct FUAFTransitionDesc;
	struct FUAFAnimNodeDesc;
}

struct FAlphaBlendArgs;
struct FUAFAssetInstance;
class UUAFBlendProfile;

USTRUCT()
struct FUAFStateTreeContext
{
	GENERATED_BODY()
	virtual ~FUAFStateTreeContext() {};
	
	struct FPlaybackInfo
	{
		float PlaybackRatio = 0.f;
    	float TimeLeft = 0.f;
    	float Duration = 0.f;
    	bool bIsLooping = false;
	};

	virtual bool PushAssetOntoBlendStack(UE::UAF::FGraphAssetHandleConstView InAsset, const FAlphaBlendArgs& InBlendArguments, const UUAFBlendProfile* InBlendProfile) const { return false; };
	virtual bool StartAnimation(const UE::UAF::FUAFAnimNodeDesc* NodeDesc, const UE::UAF::FUAFTransitionDesc* TransitionDesc) const { return false; }
    virtual void QueryPlaybackInfo(FPlaybackInfo& OutPlaybackInfo) const {};
	virtual FUAFAssetInstance* GetVariablesOwner() const { return nullptr; }
	virtual UE::UAF::FUAFAnimGraphUpdateContext* GetUpdateContext() const { return nullptr; }
};


