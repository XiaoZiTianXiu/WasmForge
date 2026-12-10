// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once


#include "SceneViewExtension.h"

class AComposurePipelineBaseActor;

/**
 *	
 */
class FComposureViewExtension : public FSceneViewExtensionBase
{
public:
	FComposureViewExtension(const FAutoRegister& AutoRegister, AComposurePipelineBaseActor* Owner);

public:
	//~ ISceneViewExtension interface
	virtual void BeginRenderViewFamily(FSceneViewFamily& InViewFamily) override;
	virtual int32 GetPriority() const override;
	virtual bool IsActiveThisFrame_Internal(const FSceneViewExtensionContext& Context) const override;

private:
	TWeakObjectPtr<AComposurePipelineBaseActor> AssociatedPipelineObj;
};
