// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "SGraphNode.h"

#define UE_API RIGMAPPEREDITOR_API

class URigMapperDefinitionEditorGraphNode;

/**
 * 
 */
class SRigMapperDefinitionGraphEditorNode : public SGraphNode
{
public:
	SLATE_BEGIN_ARGS(SRigMapperDefinitionGraphEditorNode)
		{
		}

	SLATE_END_ARGS()

	/** Constructs this widget with InArgs */
	UE_API void Construct(const FArguments& InArgs, URigMapperDefinitionEditorGraphNode* InNode);
	UE_API void CreatePinWidgets() override;

protected:
	UE_API FSlateColor GetNodeColor() const;
	UE_API FText GetNodeTitle() const;
	UE_API FText GetNodeSubtitle() const;
	EVisibility GetShowNodeSubtitle() const { return GetNodeSubtitle().IsEmpty() ? EVisibility::Collapsed : EVisibility::Visible; };
	
	// SGraphNode interface
	UE_API virtual void UpdateGraphNode() override;
	UE_API virtual const FSlateBrush* GetShadowBrush(bool bSelected) const override;
	UE_API TSharedPtr<SGraphPin> CreatePinWidget(UEdGraphPin* Pin) const override;
	UE_API void AddPin(const TSharedRef<SGraphPin>& PinToAdd) override;
};

#undef UE_API
