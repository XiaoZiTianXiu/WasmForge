// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "MaterialGraph/MaterialGraphNode.h"

#include "MaterialGraphNode_FunctionCall.generated.h"

UCLASS(MinimalAPI)
class UMaterialGraphNode_FunctionCall : public UMaterialGraphNode
{
	GENERATED_UCLASS_BODY()

public:
	virtual void AllocateDefaultPins() override;
	virtual void OnAdvancedViewToggled(bool bInAdvancedViewVisible) override;
	virtual TSharedPtr<SGraphNode> CreateVisualWidget() override;
};
