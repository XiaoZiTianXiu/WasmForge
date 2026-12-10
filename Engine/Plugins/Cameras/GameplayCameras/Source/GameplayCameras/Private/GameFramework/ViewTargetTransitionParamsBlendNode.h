// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Camera/PlayerCameraManager.h"
#include "Nodes/Blends/SimpleBlendCameraNode.h"

#include "ViewTargetTransitionParamsBlendNode.generated.h"

/**
 * A blend node that implements the blend algorithms of the FViewTargetTransitionParams.
 */
UCLASS(MinimalAPI, Hidden)
class UViewTargetTransitionParamsBlendCameraNode : public USimpleBlendCameraNode
{
	GENERATED_BODY()

public:

	/** The transition params to use. */
	UPROPERTY()
	FViewTargetTransitionParams TransitionParams;

protected:

	// UCameraNode interface.
	virtual FCameraNodeEvaluatorPtr OnBuildEvaluator(FCameraNodeEvaluatorBuilder& Builder) const override;
};

