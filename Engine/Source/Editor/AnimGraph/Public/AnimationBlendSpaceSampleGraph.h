// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "UObject/ObjectMacros.h"
#include "AnimationGraph.h"
#include "AnimationBlendSpaceSampleGraph.generated.h"

class UAnimGraphNode_BlendSpaceSampleResult;

UCLASS(MinimalAPI)
class UAnimationBlendSpaceSampleGraph : public UAnimationGraph
{
	GENERATED_BODY()

public:
	// Result node within the state's animation graph
	UPROPERTY()
	TObjectPtr<UAnimGraphNode_BlendSpaceSampleResult> ResultNode;
};
