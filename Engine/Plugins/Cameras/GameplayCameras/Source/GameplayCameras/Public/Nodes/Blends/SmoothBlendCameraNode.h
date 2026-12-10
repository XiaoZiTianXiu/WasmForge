// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Nodes/Blends/SimpleBlendCameraNode.h"

#include "SmoothBlendCameraNode.generated.h"

/**
 * The smoothstep type.
 */
UENUM()
enum class ESmoothCameraBlendType
{
	SmoothStep,
	SmootherStep
};

/**
 * A blend camera node that implements the smoothstep and smoothersteps algorithms.
 */
UCLASS(MinimalAPI)
class USmoothBlendCameraNode : public USimpleFixedTimeBlendCameraNode
{
	GENERATED_BODY()

public:

	void SetCameraBlendType(ESmoothCameraBlendType BlendTypeIn) { BlendType = BlendTypeIn; }

protected:

	virtual FCameraNodeEvaluatorPtr OnBuildEvaluator(FCameraNodeEvaluatorBuilder& Builder) const override;
	
public:

	/** The type of algorithm to use. */
	UPROPERTY(EditAnywhere, Category=Blending)
	ESmoothCameraBlendType BlendType;
};

