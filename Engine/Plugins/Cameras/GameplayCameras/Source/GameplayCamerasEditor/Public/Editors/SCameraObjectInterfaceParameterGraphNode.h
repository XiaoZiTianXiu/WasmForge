// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Editors/SObjectTreeGraphNode.h"

class UCameraObjectInterfaceParameterGraphNode;

/**
 * Custom graph editor node widget for a camera rig parameter getter node.
 */
class SCameraObjectInterfaceParameterGraphNode : public SObjectTreeGraphNode
{
public:

	SLATE_BEGIN_ARGS(SCameraObjectInterfaceParameterGraphNode)
		: _GraphNode(nullptr)
	{}
		SLATE_ARGUMENT(UCameraObjectInterfaceParameterGraphNode*, GraphNode)
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs);

protected:

	// SGraphNode interface.
	virtual void UpdateGraphNode() override;
	virtual const FSlateBrush* GetShadowBrush(bool bSelected) const override;
	virtual TSharedPtr<SGraphPin> CreatePinWidget(UEdGraphPin* InPin) const override;

private:

	FText GetInterfaceParameterName() const;
};

