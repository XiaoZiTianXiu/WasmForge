// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "UObject/WeakObjectPtrTemplates.h"
#include "Widgets/SCompoundWidget.h"

class SInlineEditableTextBlock;
class UUAFLayer;

namespace UE::UAF::Layering
{
class SLayerStack;

// Inline editable name of a layer, shared by the base layer and regular layer widgets.
class SLayerName : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SLayerName)
		: _Layer(nullptr)
		{}
		SLATE_ARGUMENT(UUAFLayer*, Layer)
		SLATE_ARGUMENT(TWeakPtr<const SLayerStack>, WeakLayerStackWidget)
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs);

private:
	void EnterEditingMode() const;
	FText GetLayerName() const;
	bool IsSelected() const;
	bool VerifyLayerName(const FText& Text, FText& OutErrorMessage) const;
	void OnLayerNameCommitted(const FText& NewText, ETextCommit::Type CommitInfo) const;

	TWeakObjectPtr<UUAFLayer> Layer = nullptr;
	TWeakPtr<const SLayerStack> WeakOwnerLayerStackWidget = nullptr;
	TSharedPtr<SInlineEditableTextBlock> LayerNameWidget = nullptr;
};
}
