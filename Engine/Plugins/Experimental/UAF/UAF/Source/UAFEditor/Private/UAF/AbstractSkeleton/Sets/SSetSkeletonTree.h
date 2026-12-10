// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "EditorUndoClient.h"
#include "Widgets/SCompoundWidget.h"

class ITableRow;
class STableViewBase;
template <typename> class STreeView;
class UAbstractSkeletonSetBinding;
class FUICommandList;

namespace UE::UAF::Editor
{
	class SSetsSkeletonTreeRow;
	
	class SSetsSkeletonTree : public SCompoundWidget
	{
	public:		
		SLATE_BEGIN_ARGS(SSetsSkeletonTree) {}
			SLATE_EVENT(FSimpleDelegate, OnBoneSelected)
		SLATE_END_ARGS()

		void Construct(const FArguments& InArgs, TWeakObjectPtr<UAbstractSkeletonSetBinding> SetBinding);

		void SetSelection(const TArray<FName>& BoneNames);
		TArray<FName> GetSelection() const;

	private:
		struct FTreeItem
		{
			FName BoneName;
			FName BoundSet;

			TWeakPtr<FTreeItem> Parent;
			TArray<TSharedPtr<FTreeItem>> Children;
		};

		using FTreeItemPtr = TSharedPtr<FTreeItem>;
		
		/** SCompoundWidget */
		virtual void Tick(const FGeometry& AllocatedGeometry, const double InCurrentTime, const float InDeltaTime) override;
		virtual FReply OnKeyDown(const FGeometry& MyGeometry, const FKeyEvent& InKeyEvent) override;

		void RepopulateTreeData();

		void BindCommands();

		// Called when the bindings inside the set binding asset we're editing have been modified
		void HandleBindingsChanged();

		void HandleSkeletonChanged();

		void HandleUnbindSelection();

		void HandleSelectWithChildren();

		bool CanUnbindSelection() const;

		bool IsSelectionNonEmpty() const;
		
		bool IsSelectionSingle() const;

		// Returns a list of the provided parents and all of their descendents
		// Beware, the descendents of ParentItems should be non-overlapping!
		TArray<TSharedPtr<FTreeItem>> GetAllDescendentTreeItems(const TArray<TSharedPtr<FTreeItem>> ParentItems);
		
		TSharedRef<ITableRow> TreeView_OnGenerateRow(TSharedPtr<FTreeItem> Item, const TSharedRef<STableViewBase>& OwnerTable);
		
		void TreeView_OnGetChildren(TSharedPtr<FTreeItem> InParent, TArray<TSharedPtr<FTreeItem>>& OutChildren);

		TSharedPtr<SWidget> TreeView_OnContextMenuOpening();

		TArray<TSharedPtr<FTreeItem>> GetAllTreeItems() const;
		
	private:
		TWeakObjectPtr<UAbstractSkeletonSetBinding> SetBinding;

		TArray<TSharedPtr<FTreeItem>> RootItems;

		TSharedPtr<STreeView<TSharedPtr<FTreeItem>>> TreeView;

		FDelegateHandle OnSkeletonChangedHandle;
		FDelegateHandle OnBindingsChangedHandle;

		bool bTreeDirty = false;

		TSharedPtr<FUICommandList> CommandList;

		FSimpleDelegate OnBoneSelected;

		bool bSelecting = false;

		friend SSetsSkeletonTreeRow;
	};

}