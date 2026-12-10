// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "SPCGEditorGraphNode.h"

class UPCGEditorGraphNode;

class SPCGEditorGraphNodeCompact : public SPCGEditorGraphNode
{
public:
	SLATE_BEGIN_ARGS(SPCGEditorGraphNodeCompact) {}
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs, UPCGEditorGraphNodeBase* InNode);

	//~ Begin SGraphNode Interface
	virtual void UpdateGraphNode() override;
	virtual TSharedRef<SWidget> CreateTitleWidget(TSharedPtr<SNodeTitle> InNodeTitle) override;
	virtual const FSlateBrush* GetShadowBrush(bool bSelected) const override;
	virtual TSharedPtr<SGraphPin> CreatePinWidget(UEdGraphPin* Pin) const override;
	//~ End SGraphNode Interface

private:
	FSlateColor GetSubduedSpillColor() const;

	UPCGEditorGraphNode* PCGEditorGraphNode = nullptr;
	TSharedPtr<SNodeTitle> NodeTitle = nullptr;
};
