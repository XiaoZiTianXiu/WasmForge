// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UAF/AbstractSkeleton/Labels/SLabelBinding.h"

#include "Algo/Count.h"
#include "AssetThumbnail.h"
#include "Framework/Application/SlateApplication.h"
#include "Framework/Commands/GenericCommands.h"
#include "Framework/MultiBox/MultiBoxBuilder.h"
#include "PropertyCustomizationHelpers.h"
#include "ScopedTransaction.h"
#include "UAF/AbstractSkeleton/AbstractSkeletonLabelBinding.h"
#include "UAF/AbstractSkeleton/AbstractSkeletonLabelCollection.h"
#include "UAF/AbstractSkeleton/Labels/AttributeDragDrop.h"
#include "UAF/AbstractSkeleton/Labels/LabelDragDrop.h"
#include "SPositiveActionButton.h"
#include "Widgets/Input/SHyperlink.h"
#include "Widgets/Input/SSearchBox.h"
#include "Widgets/Notifications/SProgressBar.h"
#include "Widgets/Views/STreeView.h"

#define LOCTEXT_NAMESPACE "UE::UAF::Editor::SLabelBinding"

namespace UE::UAF::Editor
{
	void SLabelBinding::Construct(const FArguments& InArgs, TWeakObjectPtr<UAbstractSkeletonLabelBinding> InLabelBinding)
	{
		LabelBinding = InLabelBinding;
		OnHyperlinkLabel = InArgs._OnHyperlinkLabel;

		if (LabelBinding.IsValid())
		{
			OnBindingsChangedHandle = LabelBinding->RegisterOnBindingsChanged(FSimpleMulticastDelegate::FDelegate::CreateSP(this, &SLabelBinding::HandleBindingsChanged));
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
						.AutoWidth()
						.Padding(FMargin(1.0f, 1.0f))
						[
							SNew(SPositiveActionButton)
								.OnGetMenuContent(this, &SLabelBinding::CreateImportCollectionWidget)
								.Icon(FAppStyle::Get().GetBrush("Icons.Import"))
								.Text(LOCTEXT("AddButton_Text", "Import Collection"))
						]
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
						.OnGenerateRow(this, &SLabelBinding::TreeView_OnGenerateRow)
						.OnGetChildren(this, &SLabelBinding::TreeView_OnGetChildren)
						.OnContextMenuOpening(this, &SLabelBinding::TreeView_OnContextMenuOpening)
				]
		];

		RepopulateTreeData();
		ExpandAllTreeItems();
		BindCommands();
	}

	void SLabelBinding::Tick(const FGeometry& AllocatedGeometry, const double InCurrentTime, const float InDeltaTime)
	{
		if (bTreeDirty)
		{
			RepopulateTreeData();
			bTreeDirty = false;
		}

		if (const TSharedPtr<FDragDropOperation> DragOp = FSlateApplication::Get().GetDragDroppingContent(); DragOp.IsValid() && DragOp->IsOfType<FAttributeDragDropOp>())
		{
			ActiveDragAttributeType = StaticCastSharedPtr<FAttributeDragDropOp>(DragOp)->AttributeType;
		}
		else
		{
			ActiveDragAttributeType = nullptr;
		}
	}
	
	FReply SLabelBinding::OnKeyDown(const FGeometry& MyGeometry, const FKeyEvent& InKeyEvent)
	{
		if (CommandList->ProcessCommandBindings(InKeyEvent))
		{
			return FReply::Handled();
		}

		return FReply::Unhandled();
	}

	TSharedRef<ITableRow> SLabelBinding::TreeView_OnGenerateRow(FTreeItemPtr InItem, const TSharedRef<STableViewBase>& OwnerTable)
	{
		return InItem->GenerateRow(SharedThis(this), OwnerTable);
	}

	void SLabelBinding::TreeView_OnGetChildren(FTreeItemPtr InItem, TArray<FTreeItemPtr>& OutChildren)
	{
		InItem->GetChildren(OutChildren);
	}

	TSharedPtr<SWidget> SLabelBinding::TreeView_OnContextMenuOpening()
	{
		FMenuBuilder MenuBuilder(true, CommandList.ToSharedRef());

		TArray<FTreeItemPtr> Selection = TreeView->GetSelectedItems();
		if (Selection.Num() > 0)
		{
			FTreeItemPtr Selected = Selection[0]; // Single selection only

			const bool bShowMenu = Selected->GenerateContextMenu(LabelBinding.Get(), MenuBuilder);

			if (bShowMenu)
			{
				return MenuBuilder.MakeWidget();
			}
		}

		return SNullWidget::NullWidget;
	}

	void SLabelBinding::ScrollToLabel(const FUAFLabelReference InLabel)
	{
		for (const FTreeItemPtr& RootItem : RootItems)
		{
			const TSharedPtr<FTreeItem_LabelCollection> LabelItem = StaticCastSharedPtr<FTreeItem_LabelCollection>(RootItem);
			// All root items are label collection items

			if (LabelItem->LabelCollection == InLabel.LabelCollection)
			{
				for (const TSharedPtr<FTreeItem_LabelBinding>& BindingItem : LabelItem->LabelBindings)
				{
					if (BindingItem->Binding.Label == InLabel)
					{
						TreeView->RequestScrollIntoView(BindingItem);
						TreeView->SetSelection(BindingItem);
						return;
					}
				}
			}
			
		}
	}

	void SLabelBinding::RepopulateTreeData()
	{
		if (!bRepopulating)
		{
			TGuardValue<bool> RecursionGuard(bRepopulating, true);

			// Rebuild tree data
			RootItems.Reset();

			if (LabelBinding.IsValid())
			{
				for (const TObjectPtr<UAbstractSkeletonLabelCollection>& LabelCollection : LabelBinding->GetLabelCollections())
				{
					TSharedPtr<FTreeItem_LabelCollection> LabelCollectionItem = MakeShared<FTreeItem_LabelCollection>();
					LabelCollectionItem->LabelCollection = LabelCollection;

					for (const FUAFLabel& Label : LabelCollection->GetLabels())
					{
						FUAFLabelReference LabelRef;
						LabelRef.LabelGuid = Label.Guid;
						LabelRef.LabelCollection = LabelCollection;
					
						TSharedPtr<FTreeItem_LabelBinding> LabelBindingItem = MakeShared<FTreeItem_LabelBinding>();
						
						auto Binding = LabelBinding->FindBinding(LabelRef);
						if (Binding.IsSet())
						{
							LabelBindingItem->Binding = *Binding;
						}
						else
						{
							LabelBindingItem->Binding.Label.LabelCollection = LabelCollection;
							LabelBindingItem->Binding.Label.LabelGuid = Label.Guid;
							LabelBindingItem->Binding.AttributeName = NAME_None;
						}
						
						LabelCollectionItem->LabelBindings.Add(LabelBindingItem);
					}

					RootItems.Add(LabelCollectionItem);
				}
			}

			TreeView->RequestTreeRefresh();

			for (FTreeItemPtr TreeItem : GetAllTreeItems())
			{
				TreeView->SetItemExpansion(TreeItem, true);
			}

			OnTreeRefreshed.ExecuteIfBound();
		}
	}

	void SLabelBinding::ExpandAllTreeItems()
	{
		for (FTreeItemPtr TreeItem : GetAllTreeItems())
		{
			TreeView->SetItemExpansion(TreeItem, true);
		}
	}

	void SLabelBinding::BindCommands()
	{
		CommandList = MakeShareable(new FUICommandList);

		CommandList->MapAction(
			FGenericCommands::Get().Delete,
			FExecuteAction::CreateSP(this, &SLabelBinding::OnRemoveSelected)
		);
	}

	TArray<TSharedPtr<SLabelBinding::ITreeItem>> SLabelBinding::GetAllTreeItems()
	{
		TArray<FTreeItemPtr> AllItems;
		AllItems.Append(RootItems);

		for (int32 Index = 0; Index < AllItems.Num(); ++Index)
		{
			AllItems[Index]->GetChildren(AllItems);
		}

		return AllItems;
	}

	void SLabelBinding::OnImportLabelCollection()
	{
	
	}

	TSharedRef<SWidget> SLabelBinding::CreateImportCollectionWidget()
	{
		FMenuBuilder MenuBuilder(true, nullptr);

		const bool bAllowClear = false;
		const bool bAllowCopyPaste = false;

		TArray<const UClass*> AllowedClasses;
		AllowedClasses.Add(UAbstractSkeletonLabelCollection::StaticClass());

		TSharedRef<SWidget> AssetPickerWidget = PropertyCustomizationHelpers::MakeAssetPickerWithMenu(
			FAssetData(),
			bAllowClear,
			bAllowCopyPaste,
			AllowedClasses,
			PropertyCustomizationHelpers::GetNewAssetFactoriesForClasses(AllowedClasses),
			FOnShouldFilterAsset::CreateLambda([this](const FAssetData& InAssetData)
			{
				for (FTreeItemPtr TreeItem : RootItems)
				{
					const TSharedPtr<FTreeItem_LabelCollection> LabelCollectionItem = StaticCastSharedPtr<FTreeItem_LabelCollection>(TreeItem);
					// All root items are label collection items

					if (FAssetData(LabelCollectionItem->LabelCollection.Get()) == InAssetData)
					{
						return true;
					}
				}

				return false;
			}),
			FOnAssetSelected::CreateLambda([this](const FAssetData& InAssetData)
			{
				const FScopedTransaction Transaction(LOCTEXT("AddLabelCollection", "Add Label Collection"));
				LabelBinding->Modify();

				TObjectPtr<UAbstractSkeletonLabelCollection> SetCollection = CastChecked<UAbstractSkeletonLabelCollection>(InAssetData.GetAsset());

				const bool bSuccess = LabelBinding->AddLabelCollection(SetCollection.Get());
				check(bSuccess);
			}),
			FSimpleDelegate::CreateLambda([]()
			{
				FSlateApplication::Get().DismissAllMenus();
			}));

		MenuBuilder.AddWidget(AssetPickerWidget, FText::GetEmpty(), /*bNoIndent=*/ true);

		return MenuBuilder.MakeWidget();
	}

	void SLabelBinding::OnRemoveSelected()
	{
		TArray<FTreeItemPtr> Selection = TreeView->GetSelectedItems();
		
		if (ensure(Selection.Num() == 1))
		{
			FTreeItemPtr Selected = Selection[0];
			Selected->OnRemove(LabelBinding.Get());
		}
	}

	void SLabelBinding::HandleBindingsChanged()
	{
		bTreeDirty = true;
	}

	// FTreeItem_LabelCollection

	void SLabelBinding::FTreeItem_LabelCollection::GetChildren(TArray<FTreeItemPtr>& OutChildren)
	{
		OutChildren.Append(LabelBindings);
	}

	TSharedRef<ITableRow> SLabelBinding::FTreeItem_LabelCollection::GenerateRow(TWeakPtr<SLabelBinding> InLabelBindingWidget, const TSharedRef<STableViewBase>& OwnerTable)
	{
		const int32 NumBound = Algo::CountIf(LabelBindings, [](const TSharedPtr<FTreeItem_LabelBinding> InBinding) -> bool
			{
				return InBinding->Binding.AttributeName != NAME_None;
			});
		const int32 NumUnbound = LabelBindings.Num() - NumBound;

		return SNew(STableRow<FTreeItemPtr>, OwnerTable)
			[
				SNew(SHorizontalBox)
					+ SHorizontalBox::Slot()
					.FillWidth(0.5)
					.VAlign(VAlign_Center)
					.Padding(FMargin(4.0f))
					[
						SNew(SBox)
							.HeightOverride(8.0f)
							[
								SNew(SProgressBar)
									.FillColorAndOpacity(NumUnbound == 0 ? FAppStyle::Get().GetSlateColor("Colors.AccentGreen") : FAppStyle::Get().GetSlateColor("Colors.AccentBlue"))
									.FillImage(FAppStyle::Get().GetBrush("WhiteBrush"))
									.Percent(static_cast<float>(NumBound) / LabelBindings.Num())
							]
					]
					+ SHorizontalBox::Slot()
					.FillWidth(0.5)
					.Padding(FMargin(4.0f))
					[
						SNew(SObjectPropertyEntryBox)
							.AllowedClass(UAbstractSkeletonLabelCollection::StaticClass())
							.ObjectPath_Lambda([&]()
							{
								return LabelCollection->GetPathName();
							})
							.OnObjectChanged_Lambda([](const FAssetData& AssetData)
							{
								// TODO: Implement
							})
							.AllowClear(true)
							.DisplayUseSelected(true)
							.DisplayBrowse(true)
							.DisplayThumbnail(true)
							.ThumbnailPool(MakeShared<FAssetThumbnailPool>(1))
					]
			];
	}

	bool SLabelBinding::FTreeItem_LabelCollection::GenerateContextMenu(TNonNullPtr<UAbstractSkeletonLabelBinding> InLabelBinding, FMenuBuilder& MenuBuilder)
	{
		const bool bHasBoundChildren = LabelBindings.ContainsByPredicate([](const TSharedPtr<FTreeItem_LabelBinding> InBinding)
		{
			return InBinding->Binding.AttributeName != NAME_None;
		});

		if (bHasBoundChildren)
		{
			MenuBuilder.AddMenuEntry(
				LOCTEXT("UnbindAll_Label", "Unbind All"),
				LOCTEXT("UnbindAll_Tooltip", "Unbind all attributes and labels"),
				FSlateIcon(FAppStyle::GetAppStyleSetName(), "Icons.Unlink"),
				FUIAction(
					FExecuteAction::CreateLambda([InLabelBinding, this]()
						{
							const FScopedTransaction Transaction(LOCTEXT("UnbindAll", "Unbind All"));

							for (const TSharedPtr<FTreeItem_LabelBinding>& Binding : LabelBindings)
							{
								if (Binding->Binding.AttributeName != NAME_None)
								{
									const bool bSuccess = InLabelBinding->UnbindAttribute(Binding->Binding.Label);
									check(bSuccess);
								}
							}
						}
					)
				));
		}

		MenuBuilder.AddSeparator();

		MenuBuilder.AddMenuEntry(FGenericCommands::Get().Delete, NAME_None, LOCTEXT("Remove", "Remove"));

		return true;
	}

	void SLabelBinding::FTreeItem_LabelCollection::OnRemove(TNonNullPtr<UAbstractSkeletonLabelBinding> InLabelBinding)
	{
		const FScopedTransaction Transaction(LOCTEXT("RemoveLabelCollection", "Remove Label Collection"));

		const bool bSuccess = InLabelBinding->RemoveLabelCollection(LabelCollection.Get());
		check(bSuccess);
	}

	// FTreeItem_LabelBinding

	void SLabelBinding::FTreeItem_LabelBinding::GetChildren(TArray<FTreeItemPtr>& OutChildren)
	{
		// Do nothing
	}

	TSharedRef<ITableRow> SLabelBinding::FTreeItem_LabelBinding::GenerateRow(TWeakPtr<SLabelBinding> InLabelBindingWidget, const TSharedRef<STableViewBase>& OwnerTable)
	{
		TSharedPtr<SWidget> Widget;

		if (Binding.AttributeName == NAME_None)
		{
			Widget = SNew(STextBlock)
				.ColorAndOpacity(FSlateColor::UseSubduedForeground())
				.Text(FText::FromName(NAME_None));
		}
		else
		{
			Widget = SNew(SHyperlink)
				.Text(FText::FromName(Binding.AttributeName))
				.OnNavigate_Lambda([InLabelBindingWidget, this]()
					{
						InLabelBindingWidget.Pin()->OnHyperlinkLabel.ExecuteIfBound(Binding.Label);
					});
		}

		const UScriptStruct* LabelType = Binding.Label.FindType();

		return SNew(STableRow<FTreeItemPtr>, OwnerTable)
			.OnDragDetected_Lambda([this](const FGeometry& MyGeometry, const FPointerEvent& MouseEvent)
				{
					if (MouseEvent.IsMouseButtonDown(EKeys::LeftMouseButton))
					{
						const TSharedRef<FLabelDragDropOp> DragDropOp = FLabelDragDropOp::New(Binding.Label);
						return FReply::Handled().BeginDragDrop(DragDropOp);
					}

					return FReply::Unhandled();
				})
			.OnDragEnter_Lambda([this](const FDragDropEvent& DragDropEvent)
			{
				const TSharedPtr<FAttributeDragDropOp> DragDropOp = DragDropEvent.GetOperationAs<FAttributeDragDropOp>();
				if (DragDropOp.IsValid())
				{
					if (DragDropOp->AttributeType == Binding.Label.FindType())
					{
						DragDropOp->SetDropActionDescription({
							.Icon = FAppStyle::GetBrush("Icons.Link"),
							.Description = FText::Format(LOCTEXT("BindAttributeToLabel", "Bind {0} to {1}"), FText::FromName(DragDropOp->AttributeName), FText::FromName(Binding.Label.FindName())) });
					}
					else
					{
						DragDropOp->SetDropActionDescription({
							.Icon = FAppStyle::GetBrush("Icons.ErrorWithColor"),
							.Description = FText::Format(LOCTEXT("LabelAttributeTypeMismatch", "Attribute type {0} cannot bind to {1} label type"), FText::FromString(DragDropOp->AttributeType->GetName()), FText::FromString(Binding.Label.FindType()->GetName())) });
					}
				}
			})
			.OnDragLeave_Lambda([this](const FDragDropEvent& DragDropEvent)
			{
				const TSharedPtr<FAttributeDragDropOp> DragDropOp = DragDropEvent.GetOperationAs<FAttributeDragDropOp>();
				if (DragDropOp.IsValid())
				{
					DragDropOp->ClearDropActionDescription();
				}
			})
			.OnCanAcceptDrop_Lambda([this](const FDragDropEvent& DragDropEvent, EItemDropZone DropZone, FTreeItemPtr TargetTreeItem) -> TOptional<EItemDropZone>
				{
					TOptional<EItemDropZone> ReturnedDropZone;

					const TSharedPtr<FAttributeDragDropOp> DragDropOp = DragDropEvent.GetOperationAs<FAttributeDragDropOp>();
					if (DragDropOp.IsValid() && DragDropOp->AttributeType == Binding.Label.FindType())
					{
						ReturnedDropZone = EItemDropZone::OntoItem;
					}

					return ReturnedDropZone;
				})
			.OnAcceptDrop_Lambda([this](const FDragDropEvent& DragDropEvent, EItemDropZone DropZone, FTreeItemPtr TargetTreeItem) -> FReply
				{
					const TSharedPtr<FAttributeDragDropOp> DragDropOp = DragDropEvent.GetOperationAs<FAttributeDragDropOp>();

					if (DragDropOp.IsValid())
					{
						const FScopedTransaction Transaction(LOCTEXT("BindAttributeToLabelOnDrop", "Bind Attribute to Label"));

						DragDropOp->LabelBinding->UnbindAttribute(Binding.Label);
						const bool bSuccess = DragDropOp->LabelBinding->BindAttribute(Binding.Label, DragDropOp->AttributeName);
						check(bSuccess);

						return FReply::Handled();
					}

					return FReply::Unhandled();
				})
			.ShowWires(true)
			.Style(FAppStyle::Get(), "TableView.AlternatingRow")
			[
				SNew(SBorder)
				.BorderImage(FAppStyle::Get().GetBrush("WhiteBrush"))
				.Padding(0.0f)
				.BorderBackgroundColor_Lambda([InLabelBindingWidget, this]()
				{
					const TSharedPtr<SLabelBinding> LabelBindingWidget = InLabelBindingWidget.Pin();
					if (LabelBindingWidget.IsValid() && LabelBindingWidget->ActiveDragAttributeType == Binding.Label.FindType())
					{
						return FLinearColor(0.0f, 0.4f, 1.0f, 0.3f);
					}
					return FLinearColor::Transparent;
				})
				[
					SNew(SHorizontalBox)
					+ SHorizontalBox::Slot()
					.FillWidth(0.5)
					[
						SNew(SHorizontalBox)
						+ SHorizontalBox::Slot()
						.AutoWidth()
						.Padding(FMargin(4.0f))
						[
							SNew(SImage)
							.ColorAndOpacity(Binding.AttributeName == NAME_None ? FSlateColor::UseForeground() : FAppStyle::Get().GetSlateColor("Colors.AccentBlue"))
							.Image(FAppStyle::Get().GetBrush("Icons.Tag"))
						]
						+ SHorizontalBox::Slot()
						.AutoWidth()
						.Padding(FMargin(4.0f))
						[
							SNew(STextBlock)
							.Text(FText::FromName(Binding.Label.FindName()))
						]
						+ SHorizontalBox::Slot()
						.AutoWidth()
						.Padding(FMargin(4.0f))
						[
							SNew(STextBlock)
							.ColorAndOpacity(FSlateColor::UseSubduedForeground())
							.Text(LabelType ? FText::FromString(LabelType->GetName()) : FText::FromName(NAME_None))
						]
					]
					+ SHorizontalBox::Slot()
					.FillWidth(0.5)
					[
						SNew(SHorizontalBox)
						+ SHorizontalBox::Slot()
						.AutoWidth()
						.Padding(FMargin(4.0f))
						[
							SNew(SImage)
							.ColorAndOpacity(Binding.AttributeName == NAME_None ? FSlateColor::UseSubduedForeground() : FAppStyle::Get().GetSlateColor("Colors.AccentBlue"))
							.Image(Binding.AttributeName.IsNone() ?  FAppStyle::Get().GetBrush("Icons.Unlink") : FAppStyle::Get().GetBrush("Icons.Link"))
						]
						+ SHorizontalBox::Slot()
						.AutoWidth()
						.Padding(FMargin(4.0f))
						[
							Widget.ToSharedRef()
						]
					]
				]
			];
	}

	bool SLabelBinding::FTreeItem_LabelBinding::GenerateContextMenu(TNonNullPtr<UAbstractSkeletonLabelBinding> InLabelBinding, FMenuBuilder& MenuBuilder)
	{
		if (Binding.AttributeName != NAME_None)
		{
			MenuBuilder.AddMenuEntry(
				FText::Format(LOCTEXT("UnbindAttribute_Label", "Unbind {0}"), FText::FromName(Binding.AttributeName)),
				LOCTEXT("UnbindAttribute_Tooltip", "Unbind the selected attribute and label"),
				FSlateIcon(FAppStyle::GetAppStyleSetName(), "Icons.Unlink"),
				FUIAction(
					FExecuteAction::CreateLambda([InLabelBinding, this]()
						{
							const bool bSuccess = InLabelBinding->UnbindAttribute(Binding.Label);
							check(bSuccess);
						}
					)
				));

			return true;
		}

		return false;
	}

	void SLabelBinding::FTreeItem_LabelBinding::OnRemove(TNonNullPtr<UAbstractSkeletonLabelBinding> InLabelBinding)
	{
		if (Binding.AttributeName != NAME_None)
		{
			const FScopedTransaction Transaction(LOCTEXT("UnbindLabel", "Unbind Label"));

			const bool bSuccess = InLabelBinding->UnbindAttribute(Binding.Label);
			check(bSuccess);
		}
	}

}

#undef LOCTEXT_NAMESPACE