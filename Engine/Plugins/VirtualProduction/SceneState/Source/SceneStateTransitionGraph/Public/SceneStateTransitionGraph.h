// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "EdGraph/EdGraph.h"
#include "SceneStateTransitionGraph.generated.h"

class USceneStateTransitionResultNode;

UCLASS(MinimalAPI)
class USceneStateTransitionGraph : public UEdGraph
{
	GENERATED_BODY()

public:
	UPROPERTY()
	TObjectPtr<USceneStateTransitionResultNode> ResultNode;
};
