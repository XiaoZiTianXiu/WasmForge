// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "UAF/AbstractSkeleton/AbstractSkeletonLabelCollection.h"
#include "Widgets/SCompoundWidget.h"
#include "Widgets/Views/STreeView.h"


struct FUAFLabelReference;
class FTextFilterExpressionEvaluator;
class SSearchBox;

namespace UE::UAF::Editor
{
	class SLabelReferencePickerTreeView : public SCompoundWidget
	{
	public:
		using FTreeItem_Label = FUAFLabelReference;
		struct FTreeItem_LabelCollection;
		struct FTreeItem_None {};

		using FTreeItem = TVariant<FTreeItem_None, FTreeItem_LabelCollection, FTreeItem_Label>;
		using FTreeItemPtr = TSharedPtr<FTreeItem>;

		struct FTreeItem_LabelCollection
		{
			TObjectPtr<UAbstractSkeletonLabelCollection> Asset;
			TArray<FTreeItemPtr> Children;
			TArray<FTreeItemPtr> FilteredChildren;
		};
		
		using FOnLabelSelectionChangedDelegate = TDelegate<void(const FUAFLabelReference&)>;
	
		SLATE_BEGIN_ARGS(SLabelReferencePickerTreeView) {}
			SLATE_ARGUMENT(const UScriptStruct*, LabelRequiredType)
			SLATE_EVENT(FOnLabelSelectionChangedDelegate, OnLabelSelectionChanged);
		SLATE_END_ARGS()
		
		void Construct(const FArguments& InArgs);

		TSharedPtr<SSearchBox> GetWidgetToFocusOnOpen() const;

	private:
		TSharedRef<ITableRow> OnGenerateRow(FTreeItemPtr InItem, const TSharedRef<STableViewBase>& OwnerTable);
       	void OnGetChildren(FTreeItemPtr InItem, TArray<FTreeItemPtr>& OutChildren);
        void OnSelectionChanged(FTreeItemPtr InItem, ESelectInfo::Type SelectInfo);
		void OnFilterTextChanged(const FText& InFilterText);
		void RefreshFilteredItems();

		TSharedPtr<SSearchBox> SearchBox;
		TSharedPtr<STreeView<FTreeItemPtr>> TreeView;
		TArray<FTreeItemPtr> RootItems;
		TArray<FTreeItemPtr> FilteredRootItems;
		FText FilterText;
		TSharedPtr<FTextFilterExpressionEvaluator> TextFilter;

		const UScriptStruct* LabelRequiredType = nullptr;
		FOnLabelSelectionChangedDelegate OnLabelSelectionChanged;
	};
}
