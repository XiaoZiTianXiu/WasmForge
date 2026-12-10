// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "NodeFactory.h"

class SGraphNode;
class UEdGraphNode;

class FNiagaraOverviewGraphNodeFactory : public FGraphNodeFactory
{
public:
	virtual TSharedPtr<SGraphNode> CreateNodeWidget(UEdGraphNode* InNode) override;
};