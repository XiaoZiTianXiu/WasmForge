// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "EdGraphUtilities.h"
#include "EdGraph/EdGraphNode.h"
#include "Dataflow/DataflowSEditorInterface.h"
#include "NodeFactory.h"
#include "SGraphNode.h"

class UDataflowEditor;

class FDataflowGraphNodeFactory : public FGraphNodeFactory, public TSharedFromThis<FDataflowGraphNodeFactory>
{
public:
	virtual ~FDataflowGraphNodeFactory() = default;

	FDataflowGraphNodeFactory(FDataflowSEditorInterface* InDataflowInterface)
		: DataflowInterface(InDataflowInterface)
	{}

	/** Create a widget for the supplied node */
	virtual TSharedPtr<SGraphNode> CreateNodeWidget(UEdGraphNode* InNode) override;

private:
	FDataflowSEditorInterface* DataflowInterface;
};