// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Nodes/Blends/SimpleBlendCameraNode.h"

#include "LinearBlendCameraNode.generated.h"

/**
 * Linear blend node.
 */
UCLASS(MinimalAPI)
class ULinearBlendCameraNode : public USimpleFixedTimeBlendCameraNode
{
	GENERATED_BODY()

protected:

	virtual FCameraNodeEvaluatorPtr OnBuildEvaluator(FCameraNodeEvaluatorBuilder& Builder) const override;
};

