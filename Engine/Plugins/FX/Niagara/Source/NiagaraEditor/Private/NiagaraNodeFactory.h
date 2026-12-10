// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "NodeFactory.h"

class FNiagaraNodeFactory : public FGraphNodeFactory
{
public:
    virtual ~FNiagaraNodeFactory();
	/** Create a widget for the supplied node */
	virtual TSharedPtr<class SGraphNode> CreateNodeWidget(class UEdGraphNode* InNode) override;
};
