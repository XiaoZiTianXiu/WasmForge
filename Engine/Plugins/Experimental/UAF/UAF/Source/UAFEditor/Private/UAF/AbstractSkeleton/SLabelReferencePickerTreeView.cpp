// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "SLabelReferencePickerTreeView.h"

#include "AttributeTypeUtil.h"
#include "UAFStyle.h"
#include "AssetRegistry/AssetData.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "Framework/Application/SlateApplication.h"
#include "Misc/TextFilterExpressionEvaluator.h"
#include "Styling/AppStyle.h"
#include "UAF/AbstractSkeleton/LabelReference.h"
#include "Widgets/Images/SImage.h"
#include "Widgets/Input/SSearchBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Text/STextBlock.h"
#include "Widgets/Views/STableRow.h"

#define LOCTEXT_NAMESPACE "SLabelReferencePickerTreeView"

namespace UE::UAF::Editor
{
	void SLabelReferencePickerTreeView::Construct(const FArguments& InArgs)
	{
		OnLabelSelectionChanged = InArgs._OnLabelSelectionChanged;
		LabelRequiredType = InArgs._LabelRequiredType;
		TextFilter = MakeShared<FTextFilterExpressionEvaluator>(ETextFilterExpressionEvaluatorMode::Complex);

		RootItems.Add(MakeShared<FTreeItem>(TInPlaceType<FTreeItem_None>()));

		// TODO: A lot of room for optimisating/caching here to avoid loading/scanning assets each time this widget is mounted.
		// Just implementing the simple solution to get something stood up.
		FAssetRegistryModule& AssetRegistryModule = FModuleManager::LoadModuleChecked<FAssetRegistryModule>("AssetRegistry");
		
		TArray<FAssetData> Assets;
		AssetRegistryModule.Get().GetAssetsByClass(UAbstractSkeletonLabelCollection::StaticClass()->GetClassPathName(), Assets);

		for (FAssetData& Asset : Assets)
		{
			UAbstractSkeletonLabelCollection* LabelCollection = CastChecked<UAbstractSkeletonLabelCollection>(Asset.GetAsset()); // Note: Loads the asset if not already loaded
			
			FTreeItemPtr LabelCollectionTreeItem = RootItems.Add_GetRef(MakeShared<FTreeItem>(TInPlaceType<FTreeItem_LabelCollection>()));
			FTreeItem_LabelCollection& LabelCollectionTreeItemRef = LabelCollectionTreeItem->Get<FTreeItem_LabelCollection>();
			
			LabelCollectionTreeItemRef.Asset = LabelCollection;
			
			for (const FUAFLabel& Label : LabelCollection->GetLabels())
			{
				// If the required type is unset, show all labels, otherwise, only show labels with matching types.
				if (!LabelRequiredType || Label.GetTypeStruct() == LabelRequiredType)
				{
					FTreeItemPtr LabelTreeItem = LabelCollectionTreeItemRef.Children.Add_GetRef(MakeShared<FTreeItem>(TInPlaceType<FTreeItem_Label>()));
					FTreeItem_Label& LabelTreeItemRef = LabelTreeItem->Get<FTreeItem_Label>();
			
					LabelTreeItemRef.LabelCollection = LabelCollection;
					LabelTreeItemRef.LabelGuid = Label.Guid;
				}
			}
		}

		ChildSlot
		[
			SNew(SVerticalBox)
			+ SVerticalBox::Slot()
			.AutoHeight()
			[
				SAssignNew(SearchBox, SSearchBox)
				.OnTextChanged(this, &SLabelReferencePickerTreeView::OnFilterTextChanged)
			]
			+ SVerticalBox::Slot()
			.FillHeight(1.0f)
			[
				SAssignNew(TreeView, STreeView<FTreeItemPtr>)
				.TreeItemsSource(&FilteredRootItems)
				.OnGenerateRow(this, &SLabelReferencePickerTreeView::OnGenerateRow)
				.OnGetChildren(this, &SLabelReferencePickerTreeView::OnGetChildren)
				.OnSelectionChanged(this, &SLabelReferencePickerTreeView::OnSelectionChanged)
				.SelectionMode(ESelectionMode::Single)
			]
		];

		for (const FTreeItemPtr& RootItem : RootItems)
		{
			TreeView->SetItemExpansion(RootItem, true);
		}

		RefreshFilteredItems();
	}
	
	TSharedRef<ITableRow> SLabelReferencePickerTreeView::OnGenerateRow(FTreeItemPtr InItem, const TSharedRef<STableViewBase>& OwnerTable)
	{
		const FSlateBrush* Icon = nullptr;
		FSlateColor IconColor = FLinearColor::White;
		FText IconToolTip;
		FText Name;
		FText ToolTip;

		if (InItem->IsType<FTreeItem_None>())
		{
			Icon = FAppStyle::GetBrush("Icons.XCircle");
			Name = LOCTEXT("NoneLabel", "None");
			ToolTip = LOCTEXT("NoneTooltip", "Clear the currently selected label");
		}
		else if (const FTreeItem_LabelCollection* LabelCollectionItem = InItem->TryGet<FTreeItem_LabelCollection>())
		{
			Name = FText::FromString(LabelCollectionItem->Asset->GetName());
			ToolTip = FText::FromString(LabelCollectionItem->Asset->GetPathName());
		}
		else
		{
			const FTreeItem_Label& LabelItem = InItem->Get<FTreeItem_Label>();
			const UScriptStruct* LabelType = LabelItem.FindType();
			Icon = FUAFStyle::Get().GetBrush("AbstractSkeleton.Label");
			IconColor = GetAttributeDisplayColor(LabelType);
			IconToolTip = GetAttributeDisplayText(LabelType);
			Name = FText::FromName(LabelItem.FindName());
			ToolTip = FText::Format(LOCTEXT("LabelTooltip", "{0}\nCollection: {1}"), Name, FText::FromString(LabelItem.LabelCollection->GetPathName()));
		}

		return SNew(STableRow<FTreeItemPtr>, OwnerTable)
		.ToolTipText(ToolTip)
		.Content()
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot()
			.VAlign(VAlign_Center)
			.AutoWidth()
			[
				SNew(SImage)
				.Image(Icon)
				.ColorAndOpacity(IconColor)
				.ToolTipText(IconToolTip)
			]
			+ SHorizontalBox::Slot()
			.AutoWidth()
			.Padding(4.0f, 2.0f)
			.VAlign(VAlign_Center)
			[
				SNew(STextBlock)
				.Text(Name)
				.HighlightText_Lambda([this]()
				{
					return FilterText;
				})
			]
		];
	}
    
    void SLabelReferencePickerTreeView::OnGetChildren(FTreeItemPtr InItem, TArray<FTreeItemPtr>& OutChildren)
    {
    	if (FTreeItem_LabelCollection* LabelCollectionItem = InItem->TryGet<FTreeItem_LabelCollection>())
    	{
    		OutChildren.Append(LabelCollectionItem->FilteredChildren);
    	}
    }
    
	void SLabelReferencePickerTreeView::OnSelectionChanged(FTreeItemPtr InItem, ESelectInfo::Type SelectInfo)
	{
		// A null item means the filter hid the selected row, which should not clear the label.
		if (!InItem || InItem->IsType<FTreeItem_LabelCollection>())
		{
			return;
		}

		FSlateApplication::Get().DismissAllMenus();

		const FTreeItem_Label* LabelItem = InItem->TryGet<FTreeItem_Label>();
		OnLabelSelectionChanged.ExecuteIfBound(LabelItem ? *LabelItem : FUAFLabelReference());
	}

	void SLabelReferencePickerTreeView::OnFilterTextChanged(const FText& InFilterText)
	{
		FilterText = InFilterText;
		RefreshFilteredItems();
	}

	void SLabelReferencePickerTreeView::RefreshFilteredItems()
	{
		TextFilter->SetFilterText(FilterText);
		FilteredRootItems.Reset();

		for (const FTreeItemPtr& RootItem : RootItems)
		{
			FTreeItem_LabelCollection* LabelCollectionItem = RootItem->TryGet<FTreeItem_LabelCollection>();
			if (!LabelCollectionItem)
			{
				FilteredRootItems.Add(RootItem);
				continue;
			}

			if (TextFilter->TestTextFilter(FBasicStringFilterExpressionContext(LabelCollectionItem->Asset->GetName())))
			{
				LabelCollectionItem->FilteredChildren = LabelCollectionItem->Children;
			}
			else
			{
				LabelCollectionItem->FilteredChildren.Reset();
				for (const FTreeItemPtr& LabelTreeItem : LabelCollectionItem->Children)
				{
					if (TextFilter->TestTextFilter(FBasicStringFilterExpressionContext(LabelTreeItem->Get<FTreeItem_Label>().FindName().ToString())))
					{
						LabelCollectionItem->FilteredChildren.Add(LabelTreeItem);
					}
				}
			}

			if (!LabelCollectionItem->FilteredChildren.IsEmpty())
			{
				FilteredRootItems.Add(RootItem);
			}
		}

		TreeView->RequestTreeRefresh();
	}

	TSharedPtr<SSearchBox> SLabelReferencePickerTreeView::GetWidgetToFocusOnOpen() const
	{
		return SearchBox;
	}
}

#undef LOCTEXT_NAMESPACE
