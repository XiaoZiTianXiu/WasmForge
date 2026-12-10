// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "EditorUndoClient.h"
#include "UAF/AbstractSkeleton/AbstractSkeletonLabelBinding.h"
#include "UAF/AbstractSkeleton/AbstractSkeletonLabelCollection.h"
#include "Widgets/SCompoundWidget.h"

class FMenuBuilder;
class FUICommandList;
class ITableRow;
class SSearchBox;
class STableViewBase;
template<typename> class STreeView;
class UAbstractSkeletonLabelBinding;
class UAbstractSkeletonLabelCollection;

namespace UE::UAF::Editor
{
	class SLabelBinding : public SCompoundWidget
	{
	public:
		using FLabelHyperlinkClickedDelegate = TDelegate<void(FUAFLabelReference)>;
		
		SLATE_BEGIN_ARGS(SLabelBinding) {}
			SLATE_EVENT(FLabelHyperlinkClickedDelegate, OnHyperlinkLabel)
		SLATE_END_ARGS()

		struct ITreeItem
		{
			virtual ~ITreeItem() = default;
			virtual void GetChildren(TArray<TSharedPtr<ITreeItem>>& OutChildren) = 0;
			virtual TSharedRef<ITableRow> GenerateRow(TWeakPtr<SLabelBinding> InLabelBindingWidget, const TSharedRef<STableViewBase>& OwnerTable) = 0;
			virtual bool GenerateContextMenu(TNonNullPtr<UAbstractSkeletonLabelBinding> InLabelBinding, FMenuBuilder& Menu) = 0;
			virtual void OnRemove(TNonNullPtr<UAbstractSkeletonLabelBinding> InLabelBinding) = 0;
		};

		using FTreeItemPtr = TSharedPtr<ITreeItem>;

		struct FTreeItem_LabelBinding : public ITreeItem
		{
			virtual ~FTreeItem_LabelBinding() override = default;
			virtual void GetChildren(TArray<FTreeItemPtr>& OutChildren) override;
			virtual TSharedRef<ITableRow> GenerateRow(TWeakPtr<SLabelBinding> InLabelBindingWidget, const TSharedRef<STableViewBase>& OwnerTable) override;
			virtual bool GenerateContextMenu(TNonNullPtr<UAbstractSkeletonLabelBinding> InLabelBinding, FMenuBuilder& Menu) override;
			virtual void OnRemove(TNonNullPtr<UAbstractSkeletonLabelBinding> InLabelBinding) override;

			FAbstractSkeleton_LabelBinding Binding;
		};

		struct FTreeItem_LabelCollection : public ITreeItem
		{
			virtual ~FTreeItem_LabelCollection() override = default;
			virtual void GetChildren(TArray<FTreeItemPtr>& OutChildren) override;
			virtual TSharedRef<ITableRow> GenerateRow(TWeakPtr<SLabelBinding> InLabelBindingWidget, const TSharedRef<STableViewBase>& OwnerTable) override;
			virtual bool GenerateContextMenu(TNonNullPtr<UAbstractSkeletonLabelBinding> InLabelBinding, FMenuBuilder& Menu) override;
			virtual void OnRemove(TNonNullPtr<UAbstractSkeletonLabelBinding> InLabelBinding) override;

			TWeakObjectPtr<UAbstractSkeletonLabelCollection> LabelCollection;
			TArray<TSharedPtr<FTreeItem_LabelBinding>> LabelBindings;
		};

		friend FTreeItem_LabelBinding;
		friend FTreeItem_LabelCollection;		

		void Construct(const FArguments& InArgs, TWeakObjectPtr<UAbstractSkeletonLabelBinding> InSetBinding);

		void ScrollToLabel(const FUAFLabelReference InLabel);

	private:
		void RepopulateTreeData();

		/** SCompoundWidget */
		virtual void Tick(const FGeometry& AllocatedGeometry, const double InCurrentTime, const float InDeltaTime) override;
		virtual FReply OnKeyDown(const FGeometry& MyGeometry, const FKeyEvent& InKeyEvent) override;

		TSharedRef<ITableRow> TreeView_OnGenerateRow(FTreeItemPtr InItem, const TSharedRef<STableViewBase>& OwnerTable);

		void TreeView_OnGetChildren(FTreeItemPtr InItem, TArray<FTreeItemPtr>& OutChildren);

		TSharedPtr<SWidget> TreeView_OnContextMenuOpening();

		void ExpandAllTreeItems();

		void BindCommands();

		TArray<FTreeItemPtr> GetAllTreeItems();

		void OnImportLabelCollection();

		TSharedRef<SWidget> CreateImportCollectionWidget();

		void OnRemoveSelected();

		// Called when the bindings inside the set binding asset we're editing have been modified
		void HandleBindingsChanged();
		
	public:
		TWeakObjectPtr<UAbstractSkeletonLabelBinding> LabelBinding;

	private:
		TSharedPtr<STreeView<FTreeItemPtr>> TreeView;

		TArray<FTreeItemPtr> RootItems;

		TSharedPtr<SSearchBox> SearchBox;

		TSharedPtr<FUICommandList> CommandList;

		FSimpleDelegate OnTreeRefreshed;

		FLabelHyperlinkClickedDelegate OnHyperlinkLabel;

		FDelegateHandle OnBindingsChangedHandle;

		bool bRepopulating = false;

		bool bTreeDirty = false;

		const UScriptStruct* ActiveDragAttributeType = nullptr;
	};
}