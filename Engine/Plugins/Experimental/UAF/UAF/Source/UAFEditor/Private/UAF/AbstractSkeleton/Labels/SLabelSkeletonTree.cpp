// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UAF/AbstractSkeleton/Labels/SLabelSkeletonTree.h"

#include "Animation/Skeleton.h"
#include "Framework/Commands/UIAction.h"
#include "Framework/Commands/UICommandList.h"
#include "Framework/MultiBox/MultiBoxBuilder.h"
#include "IPersonaPreviewScene.h"
#include "ReferenceSkeleton.h"
#include "ScopedTransaction.h"
#include "UAF/AbstractSkeleton/AbstractSkeletonLabelBinding.h"
#include "UAF/AbstractSkeleton/AbstractSkeletonLabelCollection.h"
#include "UAF/AbstractSkeleton/Labels/AttributeDragDrop.h"
#include "UAF/AbstractSkeleton/Labels/LabelDragDrop.h"
#include "Widgets/Input/SSearchBox.h"
#include "Widgets/Input/SHyperlink.h"
#include "Widgets/Views/STreeView.h"

#define LOCTEXT_NAMESPACE "UE::UAF::Editor::SLabelSkeletonTree"

namespace UE::UAF::Editor
{
	void SLabelSkeletonTree::Construct(const FArguments& InArgs, TWeakObjectPtr<UAbstractSkeletonLabelBinding> InLabelBinding)
	{
		LabelBinding = InLabelBinding;
		OnBoneSelected = InArgs._OnBoneSelected;
		OnLabelHyperlinkClickedDelegate = InArgs._OnHyperlinkLabel;

		if (LabelBinding.IsValid())
		{
			OnBindingsChangedHandle = LabelBinding->RegisterOnBindingsChanged(FSimpleMulticastDelegate::FDelegate::CreateSP(this, &SLabelSkeletonTree::HandleBindingsChanged));
		}

		ChildSlot
		[
			SNew(SVerticalBox)
				+ SVerticalBox::Slot()
				.AutoHeight()
				.Padding(FMargin(1.0f, 1.0f))
				[
					SNew(SHorizontalBox)
						+ SHorizontalBox::Slot()
						.FillWidth(1.0f)
						.Padding(FMargin(1.0f, 1.0f))
						[
							SAssignNew(SearchBox, SSearchBox)
								.SelectAllTextWhenFocused(true)
								.OnTextChanged_Lambda([](const FText& InText) { /* TODO: Implement */ })
								.HintText(LOCTEXT("SearchBox_Hint", "Search Labels..."))
						]
				]
				+ SVerticalBox::Slot()
				.FillHeight(1.0f)
				.Padding(FMargin(1.0f, 1.0f))
				[
					SAssignNew(TreeView, STreeView<FTreeItemPtr>)
						.SelectionMode(ESelectionMode::Single)
						.HighlightParentNodesForSelection(true)
						.TreeItemsSource(&RootItems)
						.OnGenerateRow(this, &SLabelSkeletonTree::TreeView_OnGenerateRow)
						.OnGetChildren(this, &SLabelSkeletonTree::TreeView_OnGetChildren)
						.OnContextMenuOpening(this, &SLabelSkeletonTree::TreeView_OnContextMenuOpening)
						.OnSelectionChanged_Lambda([this](FTreeItemPtr InItem, ESelectInfo::Type InSelectType)
						{
							OnBoneSelected.ExecuteIfBound();
						})
				]
		];

		RepopulateTreeData();
		ExpandAllTreeItems();
		BindCommands();
	}

	void SLabelSkeletonTree::SetSelection(const TArray<FName>& BoneNames)
	{
		if (!bSelecting)
		{
			TGuardValue<bool> Guard(bSelecting, true);
			
			TreeView->ClearSelection();
		
			for (const FTreeItemPtr& TreeItem : GetAllTreeItems())
			{
				if (BoneNames.Contains(TreeItem->BoneName))
				{
					TreeView->SetItemSelection(TreeItem, true);
					TreeView->RequestScrollIntoView(TreeItem);
				}
			}
		}
	}

	TArray<FName> SLabelSkeletonTree::GetSelection() const
	{
		TArray<FName> Selection;

		for (const FTreeItemPtr& TreeItem : TreeView->GetSelectedItems())
		{
			Selection.Add(TreeItem->BoneName);
		}

		return Selection;
	}

	void SLabelSkeletonTree::Tick(const FGeometry& AllocatedGeometry, const double InCurrentTime, const float InDeltaTime)
	{
		if (bTreeDirty)
		{
			RepopulateTreeData();
			bTreeDirty = false;
		}
	}
	
	FReply SLabelSkeletonTree::OnKeyDown(const FGeometry& MyGeometry, const FKeyEvent& InKeyEvent)
	{
		if (CommandList->ProcessCommandBindings(InKeyEvent))
		{
			return FReply::Handled();
		}

		return FReply::Unhandled();
	}

	TSharedRef<ITableRow> SLabelSkeletonTree::TreeView_OnGenerateRow(FTreeItemPtr InItem, const TSharedRef<STableViewBase>& OwnerTable)
	{
		TSharedPtr<SHorizontalBox> HBox;

		TSharedRef<ITableRow> RowWidget = SNew(STableRow<FTreeItemPtr>, OwnerTable)
			.ShowWires(true)
			.Style(FAppStyle::Get(), "TableView.AlternatingRow")
			.OnDragDetected_Lambda([this, InItem](const FGeometry& MyGeometry, const FPointerEvent& MouseEvent)
			{
				if (MouseEvent.IsMouseButtonDown(EKeys::LeftMouseButton))
				{
					const TSharedRef<FAttributeDragDropOp> DragDropOp = FAttributeDragDropOp::New(LabelBinding, InItem->BoneName, FBoneTransformAnimationAttribute::StaticStruct());
					return FReply::Handled().BeginDragDrop(DragDropOp);
				}

				return FReply::Unhandled();
			})
			.OnDragEnter_Lambda([this, InItem](const FDragDropEvent& DragDropEvent)
			{
				const TSharedPtr<FLabelDragDropOp> DragDropOp = DragDropEvent.GetOperationAs<FLabelDragDropOp>();
				if (DragDropOp.IsValid())
				{
					if (DragDropOp->Label.FindType() == FBoneTransformAnimationAttribute::StaticStruct())
					{
						DragDropOp->SetDropActionDescription({
							.Icon = FAppStyle::GetBrush("Icons.Link"),
							.Description = FText::Format(LOCTEXT("BindAttributeToLabel", "Bind {0} to {1}"), FText::FromName(InItem->BoneName), FText::FromName(DragDropOp->Label.FindName())) });
					}
					else
					{
						DragDropOp->SetDropActionDescription({
							.Icon = FAppStyle::GetBrush("Icons.ErrorWithColor"),
							.Description = FText::Format(LOCTEXT("LabelAttributeTypeMismatch", "Attribute type {0} cannot bind to {1} label type"), FText::FromString(FBoneTransformAnimationAttribute::StaticStruct()->GetName()), FText::FromString(DragDropOp->Label.FindType()->GetName())) });
					}
				}
			})
			.OnDragLeave_Lambda([this](const FDragDropEvent& DragDropEvent)
			{
				const TSharedPtr<FLabelDragDropOp> DragDropOp = DragDropEvent.GetOperationAs<FLabelDragDropOp>();
				if (DragDropOp.IsValid())
				{
					DragDropOp->ClearDropActionDescription();
				}
			})
			.OnCanAcceptDrop_Lambda([](const FDragDropEvent& DragDropEvent, EItemDropZone DropZone, TSharedPtr<FTreeItem> TargetTreeItem) -> TOptional<EItemDropZone>
				{
					TOptional<EItemDropZone> ReturnedDropZone;

					const TSharedPtr<FLabelDragDropOp> DragDropOp = DragDropEvent.GetOperationAs<FLabelDragDropOp>();
					if (DragDropOp.IsValid() && DragDropOp->Label.FindType() == FBoneTransformAnimationAttribute::StaticStruct())
					{
						ReturnedDropZone = EItemDropZone::OntoItem;
					}

					return ReturnedDropZone;
				})
			.OnAcceptDrop_Lambda([this](const FDragDropEvent& DragDropEvent, EItemDropZone DropZone, TSharedPtr<FTreeItem> TargetTreeItem) -> FReply
				{
					const TSharedPtr<FLabelDragDropOp> DragDropOp = DragDropEvent.GetOperationAs<FLabelDragDropOp>();
					
					if (DragDropOp.IsValid())
					{
						const FScopedTransaction Transaction(LOCTEXT("BindBoneToLabel", "Bind Bone to Label"));

						LabelBinding->UnbindAttribute(DragDropOp->Label);
						const bool bSuccess = LabelBinding->BindAttribute(DragDropOp->Label, TargetTreeItem->BoneName);
						check(bSuccess);

						return FReply::Handled();
					}

					return FReply::Unhandled();
				})
			[
				SAssignNew(HBox, SHorizontalBox)
					+ SHorizontalBox::Slot()
					.AutoWidth()
					.Padding(FMargin(3.0f))
					[
						SNew(SImage)
							.ColorAndOpacity(InItem->AssignedLabels.IsEmpty() ? FSlateColor::UseForeground() : FAppStyle::Get().GetSlateColor("Colors.AccentBlue"))
							.Image(FAppStyle::Get().GetBrush("SkeletonTree.Bone"))
					]
					+ SHorizontalBox::Slot()
					.AutoWidth()
					.Padding(FMargin(3.0f))
					[
						SNew(STextBlock)
							.Text(FText::FromName(InItem->BoneName))
					]
			];

		for (const FUAFLabelReference& Label : InItem->AssignedLabels)
		{
			HBox->AddSlot()
				.AutoWidth()
				.VAlign(VAlign_Center)
				.Padding(FMargin(4.0f, 0.0f))
				[
					SNew(SHorizontalBox)
					+ SHorizontalBox::Slot()
					.AutoWidth()
					.VAlign(VAlign_Center)
					.Padding(FMargin(2.0f, 0.0f))
					[
						SNew(SImage)
							.ColorAndOpacity(FAppStyle::Get().GetSlateColor("Colors.AccentBlue"))
							.DesiredSizeOverride(FVector2D(16, 16))
							.Image(FAppStyle::Get().GetBrush("Icons.Tag"))
					]
					+ SHorizontalBox::Slot()
					.AutoWidth()
					.VAlign(VAlign_Center)
					.Padding(FMargin(2.0f, 0.0f))
					[
						SNew(SHyperlink)
							.Text(FText::FromName(Label.FindName()))
							.OnNavigate_Lambda([this, Label]()
							{
								if (OnLabelHyperlinkClickedDelegate.IsBound())
								{
									OnLabelHyperlinkClickedDelegate.ExecuteIfBound(Label);
								}
							})
					]
				];
		}

		return RowWidget;
	}

	void SLabelSkeletonTree::TreeView_OnGetChildren(FTreeItemPtr InItem, TArray<FTreeItemPtr>& OutChildren)
	{
		OutChildren.Append(InItem->Children);
	}

	TSharedPtr<SWidget> SLabelSkeletonTree::TreeView_OnContextMenuOpening()
	{
		FMenuBuilder MenuBuilder(true, CommandList.ToSharedRef());

		TArray<FTreeItemPtr> Selection = TreeView->GetSelectedItems();
		if (Selection.Num() > 0)
		{
			FTreeItemPtr Selected = Selection[0]; // Single selection only

			if (Selected->AssignedLabels.Num() >= 2)
			{
				MenuBuilder.AddMenuEntry(
					LOCTEXT("UnbindAll_Label", "Unbind All"),
					LOCTEXT("UnbindAll_Tooltip", "Unbind all labels"),
					FSlateIcon(FAppStyle::GetAppStyleSetName(), "Icons.Unlink"),
					FUIAction(
						FExecuteAction::CreateLambda([this, Selected]()
							{
								const FScopedTransaction Transaction(LOCTEXT("UnbindAll", "Unbind All"));

								for (const FUAFLabelReference& Label : Selected->AssignedLabels)
								{
									const bool bSuccess = LabelBinding->UnbindAttribute(Label);
									check(bSuccess);
								}
							}
						)
					));

				MenuBuilder.AddSeparator();
			}

			for (const FUAFLabelReference& Label : Selected->AssignedLabels)
			{
				MenuBuilder.AddMenuEntry(
					FText::Format(LOCTEXT("UnbindBone_Label", "Unbind {0}"), FText::FromName(Label.FindName())),
					LOCTEXT("UnbindBone_Tooltip", "Unbind the selected bone and label"),
					FSlateIcon(FAppStyle::GetAppStyleSetName(), "Icons.Unlink"),
					FUIAction(
						FExecuteAction::CreateLambda([this, Label]()
							{
								const FScopedTransaction Transaction(FText::Format(LOCTEXT("UnbindBone_Label", "Unbind {0}"), FText::FromName(Label.FindName())));
								LabelBinding->Modify();

								const bool bSuccess = LabelBinding->UnbindAttribute(Label);
								check(bSuccess);
							}
						)
					));
			}

			return MenuBuilder.MakeWidget();
		}

		return SNullWidget::NullWidget;
	}

	void SLabelSkeletonTree::PostUndo(bool bSuccess)
	{
		RepopulateTreeData();
	}

	void SLabelSkeletonTree::PostRedo(bool bSuccess)
	{
		RepopulateTreeData();
	}

	void SLabelSkeletonTree::ScrollToBone(const FName InBoneName)
	{
		for (FTreeItemPtr TreeItem : GetAllTreeItems())
		{
			if (TreeItem->BoneName == InBoneName)
			{
				TreeView->RequestScrollIntoView(TreeItem);
				TreeView->SetSelection(TreeItem);
				return;
			}
		}
	}

	void SLabelSkeletonTree::RepopulateTreeData()
	{
		// Rebuild tree data
		RootItems.Reset();

		if (LabelBinding.IsValid())
		{
			TMap<int32, FTreeItemPtr> TreeItemsMap;

			if (const TObjectPtr<const USkeleton> Skeleton = LabelBinding->GetSkeleton())
			{
				const FReferenceSkeleton& RefSkeleton = Skeleton->GetReferenceSkeleton();
				const int32 BoneCount = RefSkeleton.GetNum();

				for (int32 BoneIndex = 0; BoneIndex < BoneCount; ++BoneIndex)
				{
					TSharedPtr<FTreeItem> TreeItem = MakeShared<FTreeItem>();
					TreeItem->BoneName = RefSkeleton.GetBoneName(BoneIndex);

					const int32 ParentIndex = RefSkeleton.GetParentIndex(BoneIndex);

					if (ParentIndex == INDEX_NONE)
					{
						RootItems.Add(TreeItem);
					}
					else
					{
						if (ensure(TreeItemsMap.Contains(ParentIndex)))
						{
							TreeItemsMap[ParentIndex]->Children.Add(TreeItem);
						}
					}

					TreeItemsMap.Add(BoneIndex, TreeItem);
				}

				for (const FAbstractSkeleton_LabelBinding& Binding : LabelBinding->GetLabelBindings())
				{
					const int32 BoneIndex = RefSkeleton.FindBoneIndex(Binding.AttributeName);
					if (ensure(BoneIndex != INDEX_NONE && TreeItemsMap.Contains(BoneIndex)))
					{
						TreeItemsMap[BoneIndex]->AssignedLabels.Add(Binding.Label);
					}
				}
			}
		}

		TreeView->RequestTreeRefresh();
		
		for (FTreeItemPtr TreeItem : GetAllTreeItems())
		{
			TreeView->SetItemExpansion(TreeItem, true);
		}
	}

	void SLabelSkeletonTree::ExpandAllTreeItems()
	{
		for (FTreeItemPtr TreeItem : GetAllTreeItems())
		{
			TreeView->SetItemExpansion(TreeItem, true);
		}
	}

	void SLabelSkeletonTree::BindCommands()
	{
		CommandList = MakeShareable(new FUICommandList);
	}

	TArray<TSharedPtr<SLabelSkeletonTree::FTreeItem>> SLabelSkeletonTree::GetAllTreeItems() const
	{
		TArray<FTreeItemPtr> AllItems;
		AllItems.Append(RootItems);

		for (int32 Index = 0; Index < AllItems.Num(); ++Index)
		{
			AllItems.Append(AllItems[Index]->Children);
		}

		return AllItems;
	}

	void SLabelSkeletonTree::HandleBindingsChanged()
	{
		bTreeDirty = true;
	}
}

#undef LOCTEXT_NAMESPACE