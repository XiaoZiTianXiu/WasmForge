// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UAF/AbstractSkeleton/Sets/SSetCollectionTreeView.h"

#include "Framework/Commands/GenericCommands.h"
#include "Framework/Commands/UICommandList.h"
#include "Framework/MultiBox/MultiBoxBuilder.h"
#include "ScopedTransaction.h"
#include "SetDragDrop.h"
#include "Widgets/Text/SInlineEditableTextBlock.h"

#define LOCTEXT_NAMESPACE "UE::UAF::Editor::SSetCollectionTreeView"

namespace UE::UAF::Editor
{
	void SSetCollectionTreeView::Construct(const FArguments& InArgs, TWeakObjectPtr<UAbstractSkeletonSetCollection> InSetCollection)
	{
		SetCollection = InSetCollection;
		OnSetsChangedHandle = SetCollection->RegisterOnSetsChanged(FSimpleMulticastDelegate::FDelegate::CreateSP(this, &SSetCollectionTreeView::OnSetsChanged));
		
		STreeView<FSetCollectionTreeItemPtr>::FArguments SuperArgs;
		SuperArgs.SelectionMode(ESelectionMode::Multi);
		SuperArgs.HighlightParentNodesForSelection(true);
		SuperArgs.TreeItemsSource(&RootItems);
		SuperArgs.OnGenerateRow(this, &SSetCollectionTreeView::TreeView_OnGenerateRow);
		SuperArgs.OnGetChildren(this, &SSetCollectionTreeView::TreeView_OnGetChildren);
		SuperArgs.OnContextMenuOpening(this, &SSetCollectionTreeView::TreeView_OnContextMenuOpening);
		SuperArgs.OnItemScrolledIntoView(this, &SSetCollectionTreeView::TreeView_OnItemScrolledIntoView);
		SuperArgs.OnMouseButtonDoubleClick(this, &SSetCollectionTreeView::TreeView_OnMouseButtonDoubleClick);
		SuperArgs.HeaderRow
		(
			SNew(SHeaderRow)
			+ SHeaderRow::Column(FName("SetHierarchy"))
			.FillWidth(1.0f)
			.DefaultLabel(LOCTEXT("TreeView_Header", "Set Hierarchy"))
		);

		STreeView<FSetCollectionTreeItemPtr>::Construct(SuperArgs);
		
		BindCommands();

		// Build the tree items on construction
		bNeedsRebuilding = true;
	}

	SSetCollectionTreeView::~SSetCollectionTreeView()
	{
		SetCollection->UnregisterOnSetsChanged(OnSetsChangedHandle);
	}

	TSharedRef<ITableRow> SSetCollectionTreeView::TreeView_OnGenerateRow(FSetCollectionTreeItemPtr InItem, const TSharedRef<STableViewBase>& OwnerTable)
	{
		TSharedPtr<SInlineEditableTextBlock> InlineWidget;

		TSharedRef<STableRow<FSetCollectionTreeItemPtr>> RowWidget = SNew(STableRow<FSetCollectionTreeItemPtr>, OwnerTable)
			.Visibility_Lambda([InItem]()
			{
				return InItem->bVisible ? EVisibility::Visible : EVisibility::Collapsed;
			})
			.Style(&FAppStyle().GetWidgetStyle<FTableRowStyle>("TableView.AlternatingRow"))
			.OnDragDetected_Lambda([this](const FGeometry& MyGeometry, const FPointerEvent& MouseEvent)
				{
					if (MouseEvent.IsMouseButtonDown(EKeys::LeftMouseButton))
					{
						TArray<FUAFSetReference> Sets;
						for (const auto& Selected : GetSelectedItems())
						{
							Sets.Add(Selected->Set);
						}
						
						const TSharedRef<FSetDragDropOp> DragDropOp = FSetDragDropOp::New(MoveTemp(Sets));
						return FReply::Handled().BeginDragDrop(DragDropOp);
					}

					return FReply::Unhandled();
				})
			.OnDragLeave_Lambda([this](const FDragDropEvent& DragDropEvent)
			{
				const TSharedPtr<FSetDragDropOp> DragDropOp = DragDropEvent.GetOperationAs<FSetDragDropOp>();
				if (DragDropOp.IsValid())
				{
					DragDropOp->bIsOverInvalidTarget = false;
					DragDropOp->ClearDropActionDescription();
				}
			})
			.OnCanAcceptDrop_Lambda([InItem, this](const FDragDropEvent& DragDropEvent, EItemDropZone DropZone, FSetCollectionTreeItemPtr TargetTreeItem) -> TOptional<EItemDropZone>
			{
				using namespace UE::UAF;

				TOptional<EItemDropZone> ReturnedDropZone;

				const TSharedPtr<FSetDragDropOp> DragDropOp = DragDropEvent.GetOperationAs<FSetDragDropOp>();
				if (DragDropOp.IsValid())
				{
					TOptional<FText> ErrorDescription;

					if (DropZone == EItemDropZone::OntoItem)
					{
						bool bAnyDraggedSetIsTarget = false;
						bool bAnyDraggedSetAncestorOfTarget = false;

						for (const FUAFSetReference& DraggedSet : DragDropOp->Sets)
						{
							bAnyDraggedSetIsTarget |= DraggedSet.SetGuid == TargetTreeItem->Set.SetGuid;
							bAnyDraggedSetAncestorOfTarget |= SetCollection->IsDescendantOf(TargetTreeItem->Set.SetGuid, DraggedSet.SetGuid);
						}

						if (!bAnyDraggedSetIsTarget && !bAnyDraggedSetAncestorOfTarget)
						{
							ReturnedDropZone = EItemDropZone::OntoItem;
						}
						else if (bAnyDraggedSetIsTarget)
						{
							ErrorDescription = LOCTEXT("CannotReparentToSelf", "Cannot reparent a set to itself");
						}
						else
						{
							ErrorDescription = LOCTEXT("CannotReparentToDescendant", "Cannot reparent a set to one of its descendants");
						}
					}
					else
					{
						bool bAnyDraggedSetAncestorOfTarget = false;
						for (const FUAFSetReference& DraggedSet : DragDropOp->Sets)
						{
							bAnyDraggedSetAncestorOfTarget |= SetCollection->IsDescendantOf(TargetTreeItem->Set.SetGuid, DraggedSet.SetGuid);
						}

						if (bAnyDraggedSetAncestorOfTarget)
						{
							ErrorDescription = LOCTEXT("CannotReparentToDescendant", "Cannot reparent a set to one of its descendants");
						}
						else
						{
							bool bAreDraggedSetsAllSiblings = true;

							for (int32 SetIndex = 0; SetIndex < DragDropOp->Sets.Num() - 1; ++SetIndex)
							{
								if (!SetCollection->IsSiblingOf(DragDropOp->Sets[SetIndex].SetGuid, DragDropOp->Sets[SetIndex + 1].SetGuid))
								{
									bAreDraggedSetsAllSiblings = false;
									break;
								}
							}

							const bool bDraggedSetsAreSiblingsOfTarget = bAreDraggedSetsAllSiblings
								&& SetCollection->IsSiblingOf(DragDropOp->Sets[0].SetGuid, TargetTreeItem->Set.SetGuid);

							if (bDraggedSetsAreSiblingsOfTarget)
							{
								ReturnedDropZone = DropZone;
							}
						}
					}

					if (ReturnedDropZone.IsSet())
					{
						DragDropOp->bIsOverInvalidTarget = false;
						const FName TargetName = InItem->Set.FindName();
						FText Description;
						if (ReturnedDropZone.GetValue() == EItemDropZone::OntoItem)
						{
							Description = FText::Format(LOCTEXT("ReparentSet", "Reparent {0} to {1}"), DragDropOp->SetsText, FText::FromName(TargetName));
						}
						else if (ReturnedDropZone.GetValue() == EItemDropZone::AboveItem)
						{
							Description = FText::Format(LOCTEXT("ReorderSetBefore", "Reorder {0} before {1}"), DragDropOp->SetsText, FText::FromName(TargetName));
						}
						else
						{
							Description = FText::Format(LOCTEXT("ReorderSetAfter", "Reorder {0} after {1}"), DragDropOp->SetsText, FText::FromName(TargetName));
						}
						DragDropOp->SetDropActionDescription({ .Icon = FUAFStyle::Get().GetBrush("AbstractSkeleton.Set"), .Description = Description });
					}
					else if (ErrorDescription.IsSet())
					{
						DragDropOp->bIsOverInvalidTarget = true;
						DragDropOp->SetDropActionDescription({ .Icon = FAppStyle::Get().GetBrush("Icons.ErrorWithColor"), .Description = ErrorDescription.GetValue() });
					}
					else
					{
						DragDropOp->bIsOverInvalidTarget = false;
						DragDropOp->ClearDropActionDescription();
					}
				}

				return ReturnedDropZone;
			})
			.OnAcceptDrop_Lambda([this](const FDragDropEvent& DragDropEvent, EItemDropZone DropZone, FSetCollectionTreeItemPtr TargetTreeItem) -> FReply
				{
					const TSharedPtr<FSetDragDropOp> DragDropOp = DragDropEvent.GetOperationAs<FSetDragDropOp>();
					if (DragDropOp.IsValid())
					{
						const FScopedTransaction Transaction(LOCTEXT("ReparentSets", "Reparent Set(s)"));

						if (DropZone == EItemDropZone::OntoItem)
						{
							for (const FUAFSetReference& Set : DragDropOp->Sets)
							{
								SetCollection->ReparentSet(Set.SetGuid, TargetTreeItem->Set.SetGuid);
							}
						}
						else if (DropZone == EItemDropZone::AboveItem)
						{
							for (const FUAFSetReference& Set : DragDropOp->Sets)
							{
								SetCollection->ReorderSiblingSets(Set.SetGuid, UAbstractSkeletonSetCollection::EOrdering::Before, TargetTreeItem->Set.SetGuid);
							}
						}
						else if (DropZone == EItemDropZone::BelowItem)
						{
							for (const FUAFSetReference& Set : DragDropOp->Sets)
							{
								SetCollection->ReorderSiblingSets(Set.SetGuid, UAbstractSkeletonSetCollection::EOrdering::After, TargetTreeItem->Set.SetGuid);
							}
						}

						return FReply::Handled();
					}

					return FReply::Unhandled();
				})
			.ShowWires(true)
			[
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot()
				.AutoWidth()
				.Padding(3.0f)
				.VAlign(VAlign_Center)
				[
					SNew(SImage)
					.Image(FAppStyle::Get().GetBrush("ClassIcon.GroupActor"))
				]
				+ SHorizontalBox::Slot()
				.AutoWidth()
				.Padding(3.0f)
				[
					SAssignNew(InlineWidget, SInlineEditableTextBlock)
					.HighlightText_Lambda([this]()
						{
							return FilterText;
						})
					.Text(FText::FromName(InItem->Set.FindName()))
					.OnVerifyTextChanged_Lambda([InItem, this](const FText& InText, FText& OutErrorMessage)
						{
							const FName OldName = InItem->Set.FindName();
							const FName NewName = FName(InText.ToString());

							if (OldName == NewName)
							{
								return true;
							}

							if (NewName.IsNone())
							{
								OutErrorMessage = LOCTEXT("SetNameInvalid", "Set name cannot be 'None'");
								return false;
							}

							const bool bSetNameAlreadyExists = SetCollection->HasSet(NewName);
							if (bSetNameAlreadyExists)
							{
								OutErrorMessage = LOCTEXT("SetNameTaken", "Set name already taken");
								return false;
							}
								
							return true;
						})
					.OnTextCommitted_Lambda([InItem, this](const FText& InText, ETextCommit::Type CommitInfo)
						{
							const FName NewName = FName(InText.ToString());

							RenameSet(InItem->Set.SetGuid, NewName);	
						})
				]
			];

		InItem->OnRequestRename.BindSP(InlineWidget.Get(), &SInlineEditableTextBlock::EnterEditingMode);

		return RowWidget;
	}

	void SSetCollectionTreeView::TreeView_OnGetChildren(FSetCollectionTreeItemPtr InItem, TArray<FSetCollectionTreeItemPtr>& OutChildren)
	{
		OutChildren = InItem->Children;
	}

	TSharedPtr<SWidget> SSetCollectionTreeView::TreeView_OnContextMenuOpening()
	{
		FMenuBuilder MenuBuilder(true, CommandList.ToSharedRef());

		MenuBuilder.AddMenuEntry(
			LOCTEXT("AddSet_Label", "Add Set"),
			LOCTEXT("AddSet_Tooltip", "Add a new set to the hierarchy"),
			FSlateIcon(FAppStyle::GetAppStyleSetName(), "Icons.Plus"),
			FUIAction(FExecuteAction::CreateSP(this, &SSetCollectionTreeView::HandleAddSet)));
		
		MenuBuilder.AddMenuEntry(FGenericCommands::Get().Rename);
		MenuBuilder.AddMenuEntry(FGenericCommands::Get().Delete);

		return MenuBuilder.MakeWidget();
	}

	void SSetCollectionTreeView::TreeView_OnItemScrolledIntoView(FSetCollectionTreeItemPtr InItem, const TSharedPtr<ITableRow>& InWidget)
	{
		if (RequestedSetItemToRename)
		{
			RequestedSetItemToRename->OnRequestRename.ExecuteIfBound();
			RequestedSetItemToRename = nullptr;
		}
	}

	void SSetCollectionTreeView::TreeView_OnMouseButtonDoubleClick(FSetCollectionTreeItemPtr InItem)
	{
		InItem->OnRequestRename.ExecuteIfBound();
	}

	void SSetCollectionTreeView::PostUndo(bool bSuccess)
	{
		bNeedsRebuilding = true;
	}

	void SSetCollectionTreeView::PostRedo(bool bSuccess)
	{
		bNeedsRebuilding = true;
	}

	void SSetCollectionTreeView::RenameSet(const FUAFSetGuid SetGuid, const FName NewSetName)
	{
		const FScopedTransaction Transaction(LOCTEXT("RenameSet", "Rename Set"));
		
		SetCollection->RenameSet(SetGuid, NewSetName);
	}

	FSetCollectionTreeItemPtr SSetCollectionTreeView::GetTreeItem(const FUAFSetGuid SetGuid)
	{
		for (FSetCollectionTreeItemPtr TreeItem : GetAllTreeItems())
		{
			if (TreeItem->Set.SetGuid == SetGuid)
			{
				return TreeItem;
			}
		}

		return nullptr;
	}

	void SSetCollectionTreeView::HandleRemoveSet()
	{
		const TArray<FSetCollectionTreeItemPtr> Selection = GetSelectedItems();
		if (!Selection.IsEmpty())
		{
			const FScopedTransaction Transaction(LOCTEXT("RemoveSets", "Remove Set(s)"));

			for (const FSetCollectionTreeItemPtr& Item : Selection)
			{
				const FUAFSetGuid SetGuidToRemove = Item->Set.SetGuid;
				ensure(SetCollection->RemoveSet(SetGuidToRemove));
			}
		}
	}

	void SSetCollectionTreeView::HandleAddSet()
	{
		const FScopedTransaction Transaction(LOCTEXT("AddSet", "Add Set"));

		const FText DefaultSetNameFormat = LOCTEXT("DefaultSetName", "NewSet_{0}");

		int32 Suffix = 0;
		FName SetName = FName(FText::Format(DefaultSetNameFormat, Suffix).ToString());
		while (SetCollection->HasSet(SetName))
		{
			++Suffix;
			SetName = FName(FText::Format(DefaultSetNameFormat, Suffix).ToString());
		}

		TArray<FSetCollectionTreeItemPtr> Selection = GetSelectedItems();
		const FUAFSetGuid ParentSetGuid = (Selection.Num() == 1) ? Selection[0]->Set.SetGuid : FUAFSetGuid();
		
		FUAFSetGuid NewSetGuid = SetCollection->AddSet(SetName, ParentSetGuid);

		// Expand the parent set tree item so we can see the new set in the tree
		FSetCollectionTreeItemPtr ParentTreeItem = GetTreeItem(ParentSetGuid);
		if (ParentTreeItem)
		{
			SetItemExpansion(ParentTreeItem, true);
		}

		RequestedSetGuidToRename = NewSetGuid;
	}
	
	void SSetCollectionTreeView::RepopulateTreeData()
	{
		// Make note of the currently selected item, if any
		TArray<FSetCollectionTreeItemPtr> Selected = GetSelectedItems();

		// Make note of all tree items collapsed
		TArray<FName> CollapsedSetNames;

		for (FSetCollectionTreeItemPtr TreeItem : GetAllTreeItems())
		{
			if (!IsItemExpanded(TreeItem) && !TreeItem->Children.IsEmpty())
			{
				CollapsedSetNames.Add(TreeItem->Set.FindName());
			}
		}

		// Rebuild tree data
		RootItems.Reset();

		TMap<FUAFSetGuid, FSetCollectionTreeItemPtr> TreeItemMap;

		for (const FUAFSet& Set : SetCollection->GetSetHierarchy())
		{
			FSetCollectionTreeItemPtr SetItem = MakeShared<FSetCollectionTreeItem>();
			SetItem->Set = FUAFSetReference(SetCollection, Set.Guid);

			if (!Set.ParentGuid.IsValid())
			{
				RootItems.Add(SetItem);
			}
			else
			{
				if (!TreeItemMap.Contains(Set.ParentGuid))
				{
					FSetCollectionTreeItemPtr ParentItem = MakeShared<FSetCollectionTreeItem>();
					ParentItem->Set = FUAFSetReference(SetCollection, Set.Guid);

					TreeItemMap.Add(Set.ParentGuid, ParentItem);
				}

				FSetCollectionTreeItemPtr ParentItem = TreeItemMap[Set.ParentGuid];
				ParentItem->Children.Add(SetItem);

			}

			TreeItemMap.Add(Set.Guid, SetItem);
		}

		// Restore expanded state of tree items and selection
		const FName SelectedSetName = Selected.IsEmpty() ? NAME_None : Selected[0]->Set.FindName();
		for (FSetCollectionTreeItemPtr TreeItem : GetAllTreeItems())
		{
			if (!CollapsedSetNames.Contains(TreeItem->Set.FindName()))
			{
				SetItemExpansion(TreeItem, true);
			}

			if (TreeItem->Set.FindName() == SelectedSetName)
			{
				SetSelection(TreeItem);
			}
		}

		UpdateTreeItemVisibility();
		RequestTreeRefresh();
	}
	
	FReply SSetCollectionTreeView::OnKeyDown(const FGeometry& MyGeometry, const FKeyEvent& InKeyEvent)
	{
		if (CommandList->ProcessCommandBindings(InKeyEvent))
		{
			return FReply::Handled();
		}

		return FReply::Unhandled();
	}

	TArray<FSetCollectionTreeItemPtr> SSetCollectionTreeView::GetAllTreeItems()
	{
		TArray<FSetCollectionTreeItemPtr> AllItems;
		AllItems.Append(RootItems);

		for (int32 Index = 0; Index < AllItems.Num(); ++Index)
		{
			AllItems.Append(AllItems[Index]->Children);
		}

		return AllItems;
	}

	FReply SSetCollectionTreeView::OnDragOver(const FGeometry& MyGeometry, const FDragDropEvent& DragDropEvent)
	{
		if (TSharedPtr<FSetDragDropOp> DragDropOp = DragDropEvent.GetOperationAs<FSetDragDropOp>())
		{
			DragDropOp->SetDropActionDescription({
				.Icon = FUAFStyle::Get().GetBrush("AbstractSkeleton.Set"),
				.Description = FText::Format(LOCTEXT("UnparentSet", "Unparent {0}"), DragDropOp->SetsText) });

			return FReply::Handled();
		}
		return FReply::Unhandled();
	}
	
	void SSetCollectionTreeView::OnDragLeave(const FDragDropEvent& DragDropEvent)
	{
		if (TSharedPtr<FSetDragDropOp> DragDropOp = DragDropEvent.GetOperationAs<FSetDragDropOp>())
		{
			DragDropOp->ClearDropActionDescription();
		}
	}
	
	FReply SSetCollectionTreeView::OnDrop(const FGeometry& MyGeometry, const FDragDropEvent& DragDropEvent)
	{
		if (TSharedPtr<FSetDragDropOp> DragDropOp = DragDropEvent.GetOperationAs<FSetDragDropOp>())
		{
			if (DragDropOp->bIsOverInvalidTarget)
			{
				return FReply::Handled();
			}

			const FScopedTransaction Transaction(LOCTEXT("UnparentSets", "Unparent Set(s)"));

			for (const FUAFSetReference& Set : DragDropOp->Sets)
			{
				SetCollection->ReparentSet(Set.SetGuid, FUAFSetGuid());
			}

			return FReply::Handled();
		}

		return FReply::Unhandled();
	}

	void SSetCollectionTreeView::BindCommands()
	{
		CommandList = MakeShareable(new FUICommandList);

		CommandList->MapAction(
			FGenericCommands::Get().Rename,
			FExecuteAction::CreateSP(this, &SSetCollectionTreeView::HandleRenameSet)
		);
	
		CommandList->MapAction(
			FGenericCommands::Get().Delete,
			FExecuteAction::CreateSP(this, &SSetCollectionTreeView::HandleRemoveSet)
		);
	}

	void SSetCollectionTreeView::HandleRenameSet()
	{
		TArray<FSetCollectionTreeItemPtr> Selected = GetSelectedItems();
		if (!Selected.IsEmpty())
		{
			RequestedSetGuidToRename = Selected[0]->Set.SetGuid;
		}
	}

	void SSetCollectionTreeView::OnSetsChanged()
	{
		bNeedsRebuilding = true;
	}

	void SSetCollectionTreeView::Tick(const FGeometry& AllottedGeometry, const double InCurrentTime, const float InDeltaTime)
	{
		STreeView<FSetCollectionTreeItemPtr>::Tick(AllottedGeometry, InCurrentTime, InDeltaTime);

		if (bNeedsRebuilding)
		{
			RepopulateTreeData();
			bNeedsRebuilding = false;
		}

		if (RequestedSetGuidToRename.IsValid())
		{
			RequestedSetItemToRename = GetTreeItem(RequestedSetGuidToRename);
			check(RequestedSetItemToRename);
			
			RequestScrollIntoView(RequestedSetItemToRename);
			RequestedSetGuidToRename = FUAFSetGuid();
		}
	}

	void SSetCollectionTreeView::UpdateTreeItemVisibility()
	{
		const FString FilterString = FilterText.ToString();
		
		const TFunction<void(FSetCollectionTreeItemPtr&)> UpdateItemVisibility = [&](FSetCollectionTreeItemPtr& Item)
			{
				bool bAnyChildVisible = false;
				for (FSetCollectionTreeItemPtr& Child : Item->Children)
				{
					UpdateItemVisibility(Child);
					bAnyChildVisible |= Child->bVisible;
				}

				bool bSelfVisible = bAnyChildVisible || Item->Set.FindName().ToString().Contains(FilterString, ESearchCase::Type::IgnoreCase);
				Item->bVisible = bSelfVisible;
			};

		for (FSetCollectionTreeItemPtr& RootItem : RootItems)
		{
			UpdateItemVisibility(RootItem);
		}
	}
	
	void SSetCollectionTreeView::SetFilterText(const FText& InText)
	{
		FilterText = InText;

		UpdateTreeItemVisibility();
	}
}

#undef LOCTEXT_NAMESPACE