// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "SGraphNode.h"

class SGraphPin;
class UEdGraphNode;
class UEdGraphPin;


class SCustomizableObjectNode : public SGraphNode
{
public:
    SLATE_BEGIN_ARGS(SCustomizableObjectNode) {}
    SLATE_END_ARGS();

    void Construct(const FArguments& InArgs, UEdGraphNode* InGraphNode);

	// SGraphNode interface
	virtual FSlateColor GetNodeTitleColor() const override;

protected:
	
	// SGraphNode interface
	virtual TSharedPtr<SGraphPin> CreatePinWidget(UEdGraphPin* Pin) const override;
	virtual void CreateBelowPinControls(TSharedPtr<SVerticalBox> MainBox) override;
	/** Lays out each group of pins of the node (UCustomizableObjectNode::GetPinGroups) inside its own framed box, and the rest of the pins as usual. */
	virtual void CreatePinWidgets() override;
	
	virtual void CreateInputSideAddButton(TSharedPtr<SVerticalBox> OutputBox) override;
    virtual void CreateOutputSideAddButton(TSharedPtr<SVerticalBox> OutputBox) override;
    virtual FReply OnAddPin() override;

private:

	/** Background of a pin group box. */
	TUniquePtr<FSlateBrush> PinGroupBackgroundBrush;

	/** Background of a pin group box while hovered. */
	TUniquePtr<FSlateBrush> PinGroupBackgroundHoveredBrush;

	/** Background of the title row of a pin group box. */
	TUniquePtr<FSlateBrush> PinGroupHeaderBrush;
};
