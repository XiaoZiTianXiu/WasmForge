// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "OutlinerColumns.h"

#include "IAnimNextRigVMExportInterface.h"
#include "ISceneOutliner.h"
#include "OutlinerAccessSpecifierItem.h"
#include "CommonOutlinerMode.h"
#include "Misc/NotifyHook.h"
#include "UObject/NameTypes.h"
#include "Widgets/Images/SImage.h"
#include "Widgets/Input/SButton.h"

#define LOCTEXT_NAMESPACE "OutlinerColumns"

namespace UE::UAF::Editor
{

FLazyName OutlinerAccessSpecifier("OutlinerAccessSpecifier");

FOutlinerAccessSpecifierColumn::FOutlinerAccessSpecifierColumn(ISceneOutliner& SceneOutliner) : WeakSceneOutliner(StaticCastSharedRef<ISceneOutliner>(SceneOutliner.AsShared())) {}

FName FOutlinerAccessSpecifierColumn::GetID()
{
	return OutlinerAccessSpecifier;
}

SHeaderRow::FColumn::FArguments FOutlinerAccessSpecifierColumn::ConstructHeaderRowColumn()
{
	return
		SHeaderRow::Column(GetColumnID())
		.FixedWidth(24.0f)
		.HAlignHeader(HAlign_Center)
		.VAlignHeader(VAlign_Center)
		.HAlignCell(HAlign_Fill)
		.VAlignCell(VAlign_Fill)
		[
			SNew(SBox) 
			.VAlign(VAlign_Center)
			.HAlign(HAlign_Center)
			[
				SNew(SImage)
				.ColorAndOpacity(FSlateColor::UseForeground())
				.Image(FAppStyle::GetBrush("Level.VisibleIcon16x"))
				.ToolTipText(LOCTEXT("AccessSpecifierAccessLevelTooltip", "Access level of this entry"))
			]
		];
}

class SOutlinerAccessSpecifier : public SCompoundWidget, public FNotifyHook
{
	SLATE_BEGIN_ARGS(SOutlinerAccessSpecifier) {}
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs, FOutlinerAccessSpecifierItem& InTreeItem, ISceneOutliner& SceneOutliner, const STableRow<FSceneOutlinerTreeItemPtr>& InRow)
	{
		WeakTreeItem = StaticCastSharedRef<FOutlinerAccessSpecifierItem>(InTreeItem.AsShared());

		ChildSlot
		[
			SNew(SBox)
			.IsEnabled(!InTreeItem.IsValid())
			.WidthOverride(16.0f)
			.HeightOverride(16.0f)
			.VAlign(VAlign_Center)
			.HAlign(HAlign_Center)
			.IsEnabled(this, &SOutlinerAccessSpecifier::IsButtonEnabled)
			[
				SNew(SButton)
				.ButtonStyle(FAppStyle::Get(), "HoverHintOnly")
				.OnClicked(this, &SOutlinerAccessSpecifier::OnClicked)
				.Content()
				[
					SNew(SImage)
					.ColorAndOpacity(FSlateColor::UseForeground())
					.Image(this, &SOutlinerAccessSpecifier::GetImage)
					.ToolTipText(this, &SOutlinerAccessSpecifier::GetTooltipText)
				]
			]
		];
	}

	FReply OnClicked() const
	{
		TSharedPtr<FOutlinerAccessSpecifierItem> TreeItem = WeakTreeItem.Pin();
		if(!TreeItem.IsValid() || !TreeItem->IsValid())
		{
			return FReply::Unhandled();
		}

		TreeItem->SetExportScope(UE::UAF::IsCrossAssetVisible(TreeItem->GetExportScope()) ? EUAFVariableScope::Local : EUAFVariableScope::Internal);

		return FReply::Handled();	// Fall through so we dont deselect our item
	}

	const FSlateBrush* GetImage() const
	{
		TSharedPtr<FOutlinerAccessSpecifierItem> TreeItem = WeakTreeItem.Pin();
		if(!TreeItem.IsValid() || !TreeItem->IsValid())
		{
			return nullptr;
		}

		return UE::UAF::IsCrossAssetVisible(TreeItem->GetExportScope()) ?
			FAppStyle::GetBrush("Level.VisibleIcon16x") :
			FAppStyle::GetBrush("Level.NotVisibleHighlightIcon16x");
	}

	bool IsButtonEnabled() const
	{
		TSharedPtr<FOutlinerAccessSpecifierItem> TreeItem = WeakTreeItem.Pin();
		if(!TreeItem.IsValid() || !TreeItem->IsValid())
		{
			return false;
		}

		// The toggle only switches between Internal and Local, so it would turn a Parameter into an Internal variable.
		return TreeItem->CanSetExportScope() && !UE::UAF::IsParameter(TreeItem->GetExportScope());
	}

	FText GetTooltipText() const
	{
		TSharedPtr<FOutlinerAccessSpecifierItem> TreeItem = WeakTreeItem.Pin();
		if(!TreeItem.IsValid() || !TreeItem->IsValid())
		{
			return FText::GetEmpty();
		}

		if (UE::UAF::IsParameter(TreeItem->GetExportScope()))
		{
			return LOCTEXT("ParameterSpecifierEntryTooltip", "This entry is a parameter.\nThis means that it is public, and that the nodes that play this asset can bind it.\nChange its scope to hide it.");
		}

		const FText AccessSpecifier = UE::UAF::IsCrossAssetVisible(TreeItem->GetExportScope()) ? LOCTEXT("PublicSpecifier", "public") : LOCTEXT("PrivateSpecifier", "private");
		const FText AccessSpecifierDesc = UE::UAF::IsCrossAssetVisible(TreeItem->GetExportScope()) ?
			LOCTEXT("PublicSpecifierDesc", "This means that the entry is usable from gameplay and from other AnimNext assets") :
			LOCTEXT("PrivateSpecifierDesc", "This means that the entry is only usable inside this asset");
		return FText::Format(LOCTEXT("AccessSpecifierEntryTooltip", "This entry is {0}.\n{1}"), AccessSpecifier, AccessSpecifierDesc);
	}

	TWeakPtr<FOutlinerAccessSpecifierItem> WeakTreeItem;
};

const TSharedRef<SWidget> FOutlinerAccessSpecifierColumn::ConstructRowWidget(FSceneOutlinerTreeItemRef Item, const STableRow<FSceneOutlinerTreeItemPtr>& Row)
{
	FOutlinerAccessSpecifierItem* TreeItem = Item->CastTo<FOutlinerAccessSpecifierItem>();
	if(TreeItem == nullptr || !TreeItem->IsValid())
	{
		return SNullWidget::NullWidget;
	}

	return SNew(SOutlinerAccessSpecifier, *TreeItem, WeakSceneOutliner.Pin().ToSharedRef().Get(), Row);
}

}

#undef LOCTEXT_NAMESPACE // "OutlinerColumns"
