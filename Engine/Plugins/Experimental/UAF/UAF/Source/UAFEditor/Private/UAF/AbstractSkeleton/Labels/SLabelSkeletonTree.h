// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "EditorUndoClient.h"
#include "UAF/AbstractSkeleton/AbstractSkeletonLabelBinding.h"
#include "Widgets/SCompoundWidget.h"

class FUICommandList;
class ITableRow;
class STableViewBase;
class SSearchBox;
template<typename> class STreeView;
class UAbstractSkeletonLabelBinding;
class UAbstractSkeletonLabelCollection;

namespace UE::UAF::Editor
{
	class SLabelSkeletonTree : public SCompoundWidget, public FSelfRegisteringEditorUndoClient
	{
	public:
		struct FTreeItem
		{
			FName BoneName;
			TArray<TSharedPtr<FTreeItem>> Children;
			TArray<FUAFLabelReference> AssignedLabels;
		};
		
		using FTreeItemPtr = TSharedPtr<FTreeItem>;
		using FLabelHyperlinkClickedDelegate = TDelegate<void(FUAFLabelReference)>;
		
		SLATE_BEGIN_ARGS(SLabelSkeletonTree) {}
			SLATE_EVENT(FSimpleDelegate, OnBoneSelected)
			SLATE_EVENT(FLabelHyperlinkClickedDelegate, OnHyperlinkLabel)
		SLATE_END_ARGS()

		void Construct(const FArguments& InArgs, TWeakObjectPtr<UAbstractSkeletonLabelBinding> InLabelBinding);

		void SetSelection(const TArray<FName>& BoneNames);
		TArray<FName> GetSelection() const;

		void ScrollToBone(const FName BoneName);
		
	private:
		/** FSelfRegisteringEditorUndoClient interface */
		virtual void PostUndo(bool bSuccess) override;
		virtual void PostRedo(bool bSuccess) override;

		virtual void Tick(const FGeometry& AllocatedGeometry, const double InCurrentTime, const float InDeltaTime) override;
		virtual FReply OnKeyDown(const FGeometry& MyGeometry, const FKeyEvent& InKeyEvent) override;

		void RepopulateTreeData();
		
		void BindCommands();
		
		TSharedRef<ITableRow> TreeView_OnGenerateRow(FTreeItemPtr InItem, const TSharedRef<STableViewBase>& OwnerTable);

		void TreeView_OnGetChildren(FTreeItemPtr InItem, TArray<FTreeItemPtr>& OutChildren);

		TSharedPtr<SWidget> TreeView_OnContextMenuOpening();

		void ExpandAllTreeItems();

		TArray<FTreeItemPtr> GetAllTreeItems() const;

		// Called when the bindings inside the label binding asset we're editing have been modified
		void HandleBindingsChanged();
		
	public:
		TWeakObjectPtr<UAbstractSkeletonLabelBinding> LabelBinding;

	private:
		TSharedPtr<STreeView<FTreeItemPtr>> TreeView;

		TArray<FTreeItemPtr> RootItems;

		TSharedPtr<SSearchBox> SearchBox;

		TSharedPtr<FUICommandList> CommandList;

		FSimpleDelegate OnBoneSelected;

		FDelegateHandle OnBindingsChangedHandle;

		FLabelHyperlinkClickedDelegate OnLabelHyperlinkClickedDelegate;

		bool bTreeDirty = false;

		bool bSelecting = false;
	};
}