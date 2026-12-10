// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Widgets/SLayerName.h"

#include "AnimNextRigVMAssetEditorData.h"
#include "ScopedTransaction.h"
#include "Layers/UAFLayer.h"
#include "Widgets/SLayerStack.h"
#include "Widgets/Text/SInlineEditableTextBlock.h"

#define LOCTEXT_NAMESPACE "FUAFLayerNameWidget"

namespace UE::UAF::Layering
{

void SLayerName::Construct(const FArguments& InArgs)
{
	Layer = InArgs._Layer;
	WeakOwnerLayerStackWidget = InArgs._WeakLayerStackWidget;

	ChildSlot
	[
		SAssignNew(LayerNameWidget, SInlineEditableTextBlock)
		.OnTextCommitted(this, &SLayerName::OnLayerNameCommitted)
		.ToolTipText(LOCTEXT("LayerNameTooltip", "The name of this layer. The name has to be unique within the layer stack"))
		.Text(this, &SLayerName::GetLayerName)
		.IsSelected(this, &SLayerName::IsSelected)
		// Setting this to 0 avoids bubbling up the double click event to the layer itself
		// and be consumed by its double click event handling
		.DoubleSelectDelay(0.0f)
		.OnVerifyTextChanged(this, &SLayerName::VerifyLayerName)
	];

	if (Layer.IsValid())
	{
		Layer->OnRenameRequestedDelegate.BindSP(this, &SLayerName::EnterEditingMode);
	}
}

void SLayerName::EnterEditingMode() const
{
	if (LayerNameWidget.IsValid())
	{
		LayerNameWidget->EnterEditingMode();
	}
}

FText SLayerName::GetLayerName() const
{
	if (Layer.IsValid())
	{
		return FText::FromName(Layer->GetLayerName());
	}
	return FText();
}

bool SLayerName::IsSelected() const
{
	if (const TSharedPtr<const SLayerStack> LayerStack = WeakOwnerLayerStackWidget.Pin())
	{
		return LayerStack->IsLayerSelected(Layer.Get());
	}

	return false;
}

bool SLayerName::VerifyLayerName(const FText& Text, FText& OutErrorMessage) const
{
	if (Layer.IsValid())
	{
		if (Layer->IsLayerNameValid(FName(Text.ToString())))
		{
			return true;
		}

		OutErrorMessage = LOCTEXT("InvalidLayerName", "Invalid layer name. Layer names have to be unique within the layer stack and not none.");
	}

	return false;
}

void SLayerName::OnLayerNameCommitted(const FText& NewText, ETextCommit::Type CommitInfo) const
{
	if (!Layer.IsValid())
	{
		return;
	}

	// Committing also happens when focus is lost without an edit, which would otherwise leave an empty undo entry and dirty the asset
	const FName NewLayerName(NewText.ToString());
	if (NewLayerName.IsEqual(Layer->GetLayerName(), ENameCase::CaseSensitive))
	{
		return;
	}

	const FScopedTransaction Transaction(LOCTEXT("RenameLayerAction", "Rename Layer"));
	Layer->Modify();
	Layer->RenameLayer(NewLayerName);
	Layer->BroadcastModified(EAnimNextEditorDataNotifType::PropertyChanged);
}

}

#undef LOCTEXT_NAMESPACE
