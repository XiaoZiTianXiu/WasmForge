// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "AnimGraphNode_Root.h"

#include "AnimGraphNode_BlendStackResult.generated.h"

UCLASS(MinimalAPI)
class UAnimGraphNode_BlendStackResult : public UAnimGraphNode_Root
{
	GENERATED_BODY()

	virtual bool IsNodeRootSet() const override;
};