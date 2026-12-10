// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UAF/AbstractSkeleton/Labels/SLabelCollection.h"

#include "PropertyCustomizationHelpers.h"
#include "Framework/Commands/GenericCommands.h"
#include "Framework/MultiBox/MultiBoxBuilder.h"
#include "ScopedTransaction.h"
#include "UAF/AbstractSkeleton/AbstractSkeletonLabelCollection.h"
#include "SPositiveActionButton.h"
#include "Animation/BuiltInAttributeTypes.h"
#include "Widgets/Input/SSearchBox.h"
#include "Widgets/Text/SInlineEditableTextBlock.h"
#include "DragAndDrop/DecoratedDragDropOp.h"
#include "UAF/AbstractSkeleton/LabelReference.h"
#include "UAF/Attributes/EngineAttributes.h"
#include "UAF/AbstractSkeleton/SAttributeTypeComboBox.h"
#include "Widgets/Text/SRichTextBlock.h"
#include "Widgets/Views/SListView.h"

#define LOCTEXT_NAMESPACE "UE::UAF::Editor::SLabelCollection"

namespace UE::UAF::Editor
{
	class FLabelCollectionLabelDragDropOp : public FDecoratedDragDropOp
	{
	public:
		DRAG_DROP_OPERATOR_TYPE(FLabelCollectionLabelDragDropOp, FDecoratedDragDropOp)

		enum class EAction
		{
			None,
			SwapLabels,
			MoveLabelAbove,
			MoveLabelBelow
		};

		static TSharedRef<FLabelCollectionLabelDragDropOp> New(const FUAFLabelReference InLabel)
		{
			TSharedRef<FLabelCollectionLabelDragDropOp> Operation = MakeShared<FLabelCollectionLabelDragDropOp>();
			Operation->Label = InLabel;
			Operation->Construct();

			return Operation;
		}

		TSharedPtr<SWidget> GetDefaultDecorator() const override
		{
			TSharedRef<SHorizontalBox> VBox = SNew(SHorizontalBox);

			// EAction::None
			VBox->AddSlot()
				[
					SNew(SHorizontalBox)
					.Visibility_Lambda([this]()
					{
						return Action == EAction::None ? EVisibility::Visible : EVisibility::Collapsed;
					})
					+ SHorizontalBox::Slot()
					.AutoWidth()
					[
						SNew(STextBlock)
							.Text_Lambda([this]()
							{
								return FText::FromName(Label.FindName());
							})
					]
				];

			// EAction::SwapLabels
			VBox->AddSlot()
				[
					SNew(SHorizontalBox)
					.Visibility_Lambda([this]()
					{
						return Action == EAction::SwapLabels ? EVisibility::Visible : EVisibility::Collapsed;
					})
					+ SHorizontalBox::Slot()
					.AutoWidth()
					[
						SNew(SRichTextBlock)
							.DecoratorStyleSet(&FAppStyle::Get())
							.Text_Lambda([this]()
								{
									return FText::Format(LOCTEXT("SwapLabels", "Swap <RichTextBlock.Bold>{0}</> with <RichTextBlock.Bold>{1}</>"), FText::FromName(Label.FindName()), ActionLabel);
								})
					]
				];
			
			// EAction::SwapLabels
			VBox->AddSlot()
				[
					SNew(SHorizontalBox)
					.Visibility_Lambda([this]()
					{
						return Action == EAction::MoveLabelAbove ? EVisibility::Visible : EVisibility::Collapsed;
					})
					+ SHorizontalBox::Slot()
					.AutoWidth()
					[
						SNew(SRichTextBlock)
							.DecoratorStyleSet(&FAppStyle::Get())
							.Text_Lambda([this]()
								{
									return FText::Format(LOCTEXT("MoveAbove", "Move <RichTextBlock.Bold>{0}</> above <RichTextBlock.Bold>{1}</>"), FText::FromName(Label.FindName()), ActionLabel);
								})
					]
				];
			
			// EAction::SwapLabels
			VBox->AddSlot()
				[
					SNew(SHorizontalBox)
					.Visibility_Lambda([this]()
					{
						return Action == EAction::MoveLabelBelow ? EVisibility::Visible : EVisibility::Collapsed;
					})
					+ SHorizontalBox::Slot()
					.Padding(3.0f)
					.AutoWidth()
					[
						SNew(SRichTextBlock)
							.DecoratorStyleSet(&FAppStyle::Get())
							.Text_Lambda([this]()
								{
									return FText::Format(LOCTEXT("MoveBelow", "Move <RichTextBlock.Bold>{0}</> below <RichTextBlock.Bold>{1}</>"), FText::FromName(Label.FindName()), ActionLabel);
								})
					]
				];
			
			return SNew(SBorder)
				.Visibility(EVisibility::Visible)
				.BorderImage(FAppStyle::GetBrush("Menu.Background"))
				.Padding(FMargin(8.0f, 4.0f))
				[
					VBox
				];
		}
		
		void SetAction(const EAction InAction, const FText InLabel)
		{
			ActionLabel = InLabel;
			Action = InAction;
		}

		void ClearAction()
		{
			ActionLabel = FText();
			Action = EAction::None;
		}
		
		EAction Action = EAction::None;
		
		FText ActionLabel;
	
		FUAFLabelReference Label;
	};

	class SLabelCollectionRow : public SMultiColumnTableRow<SLabelCollection::FListItemPtr>
	{
	public:
		SLATE_BEGIN_ARGS(SLabelCollectionRow) {}
			SLATE_ARGUMENT(SLabelCollection::FListItemPtr, Item)
			SLATE_ATTRIBUTE(FText, FilterText)
		SLATE_END_ARGS()

		void Construct(const FArguments& InArgs, const TSharedRef<STableViewBase>& OwnerTableView)
		{
			Item = InArgs._Item;
			FilterText = InArgs._FilterText;

			SMultiColumnTableRow<SLabelCollection::FListItemPtr>::Construct(
				SMultiColumnTableRow<SLabelCollection::FListItemPtr>::FArguments()
				.Style(&FAppStyle().GetWidgetStyle<FTableRowStyle>("TableView.AlternatingRow"))
				.OnDragLeave_Lambda([this](const FDragDropEvent& DragDropEvent)
				{
					const TSharedPtr<FLabelCollectionLabelDragDropOp> DragDropOp = DragDropEvent.GetOperationAs<FLabelCollectionLabelDragDropOp>();
					if (DragDropOp.IsValid())
					{
						DragDropOp->ClearAction();
					}
				})
				.OnDragDetected_Lambda([this](const FGeometry& MyGeometry, const FPointerEvent& MouseEvent)
				{
					if (MouseEvent.IsMouseButtonDown(EKeys::LeftMouseButton))
					{
						const TSharedRef<FLabelCollectionLabelDragDropOp> DragDropOp = FLabelCollectionLabelDragDropOp::New(Item->Label);
						return FReply::Handled().BeginDragDrop(DragDropOp);
					}

					return FReply::Unhandled();
				})
				.OnCanAcceptDrop_Lambda([](const FDragDropEvent& DragDropEvent, EItemDropZone DropZone, SLabelCollection::FListItemPtr TargetTreeItem) -> TOptional<EItemDropZone>
				{
					using namespace UE::UAF;

					TOptional<EItemDropZone> ReturnedDropZone;

					const TSharedPtr<FLabelCollectionLabelDragDropOp> DragDropOp = DragDropEvent.GetOperationAs<FLabelCollectionLabelDragDropOp>();
					if (DragDropOp.IsValid() && DragDropOp->Label != TargetTreeItem->Label)
					{
						if (DropZone == EItemDropZone::OntoItem)
						{
							DragDropOp->SetAction(FLabelCollectionLabelDragDropOp::EAction::SwapLabels, FText::FromName(TargetTreeItem->Label.FindName()));
						}
						else if (DropZone == EItemDropZone::AboveItem)
						{
							DragDropOp->SetAction(FLabelCollectionLabelDragDropOp::EAction::MoveLabelAbove, FText::FromName(TargetTreeItem->Label.FindName()));
						}
						else if (DropZone == EItemDropZone::BelowItem)
						{
							DragDropOp->SetAction(FLabelCollectionLabelDragDropOp::EAction::MoveLabelBelow, FText::FromName(TargetTreeItem->Label.FindName()));
						}
						
						ReturnedDropZone = DropZone;
					}

					return ReturnedDropZone;
				})
				.OnAcceptDrop_Lambda([this](const FDragDropEvent& DragDropEvent, EItemDropZone DropZone, SLabelCollection::FListItemPtr TargetTreeItem) -> FReply
				{
					const TSharedPtr<FLabelCollectionLabelDragDropOp> DragDropOp = DragDropEvent.GetOperationAs<FLabelCollectionLabelDragDropOp>();
					if (DragDropOp.IsValid())
					{
						const FScopedTransaction Transaction(LOCTEXT("MoveLabel", "Move Label"));

						if (DropZone == EItemDropZone::OntoItem)
						{
							Item->Label.LabelCollection->SwapLabels(DragDropOp->Label.LabelGuid, TargetTreeItem->Label.LabelGuid);
						}
						else if (DropZone == EItemDropZone::BelowItem)
						{
							Item->Label.LabelCollection->MoveLabelAfter(DragDropOp->Label.LabelGuid, TargetTreeItem->Label.LabelGuid);
						}
						else
						{
							Item->Label.LabelCollection->MoveLabelBefore(DragDropOp->Label.LabelGuid, TargetTreeItem->Label.LabelGuid);
						}

						return FReply::Handled();
					}

					return FReply::Unhandled();
				}),
			OwnerTableView);
		}

		virtual TSharedRef<SWidget> GenerateWidgetForColumn(const FName& ColumnName) override
		{
			if (ColumnName == "Labels")
			{
				Item->OnRequestRename = SLabelCollection::FListItem::FOnRequestRename::CreateLambda([this]()
                {
					InlineWidget->EnterEditingMode();
                });

				return SNew(SHorizontalBox)
				+ SHorizontalBox::Slot()
				.AutoWidth()
				.VAlign(VAlign_Center)
				.Padding(3.0f)
				[
					SNew(SImage)
					.Image(FAppStyle::Get().GetBrush("Icons.Tag"))
				]
				+ SHorizontalBox::Slot()
				.FillWidth(1.0)
				.AutoWidth()
				.Padding(3.0f)
				[
					SAssignNew(InlineWidget, SInlineEditableTextBlock)
					.HighlightText(FilterText)
					.Text(FText::FromName(Item->Label.FindName()))
					.OnVerifyTextChanged_Lambda([this](const FText& InText, FText& OutErrorMessage)
					{
						const FName NewName = FName(InText.ToString());

						if (Item->Label.FindName() == NewName)
						{
							return true;
						}

						check(Item->CanRenameTo.IsBound());
						if (Item->CanRenameTo.Execute(Item->Label, NewName))
						{
							return true;
						}
						else
						{
							OutErrorMessage = LOCTEXT("SetNameTaken", "Name already taken");
							return false;
						}
					})
					.OnTextCommitted_Lambda([this](const FText& InText, ETextCommit::Type CommitInfo)
					{
						const FName NewName = FName(InText.ToString());

						Item->OnRenamed.ExecuteIfBound(Item->Label, NewName);
					})
				];
			}
			else
			{
				return SNew(SHorizontalBox)
				+ SHorizontalBox::Slot()
				.AutoWidth()
				.VAlign(VAlign_Center)
				.Padding(2, 2)
				[
					SNew(SAttributeTypeComboBox)
					.IncludeFlags(EIncludeValueMapTypesFlag::Bound)
					.SelectedType_Lambda([this]()
					{
						return Item->Label.FindType();
					})
					.OnTypeSelected_Lambda([this](const UScriptStruct* InNewAttributeType)
					{
						Item->OnTypeChanged.ExecuteIfBound(Item->Label, InNewAttributeType);
					})
				];
			}
		}
		
	private:
		SLabelCollection::FListItemPtr Item;
		TSharedPtr<SInlineEditableTextBlock> InlineWidget;
		TAttribute<FText> FilterText;
	};

	SLabelCollection::~SLabelCollection()
	{
		LabelCollection->UnregisterOnLabelsChanged(OnLabelsChangedDelegateHandle);
	}
	
	void SLabelCollection::Construct(const FArguments& InArgs, TWeakObjectPtr<UAbstractSkeletonLabelCollection> InLabelCollection)
	{
		LabelCollection = InLabelCollection;

		OnLabelsChangedDelegateHandle = LabelCollection->RegisterOnLabelsChanged(FSimpleMulticastDelegate::FDelegate::CreateSP(this, &SLabelCollection::HandleLabelsChanged));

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
								.OnClicked_Lambda([this]()
								{
									HandleAddLabel();
									return FReply::Handled();
								})
								.Icon(FAppStyle::Get().GetBrush("Icons.Plus"))
								.Text(LOCTEXT("AddButton_Text", "Add Label"))
						]
						+ SHorizontalBox::Slot()
						.FillWidth(1.0f)
						.Padding(FMargin(1.0f, 1.0f))
						[
							SAssignNew(SearchBox, SSearchBox)
								.SelectAllTextWhenFocused(true)
								.OnTextChanged_Lambda([this](const FText& InText)
								{
									SearchText = InText;
									ApplySearchFilter();
								})
								.HintText(LOCTEXT("SearchBox_Hint", "Search Labels..."))
						]
				]
				+ SVerticalBox::Slot()
				.FillHeight(1.0f)
				.Padding(FMargin(1.0f, 1.0f))
				[
					SAssignNew(ListView, SListView<FListItemPtr>)
						.SelectionMode(ESelectionMode::Single)
						.ListItemsSource(&FilteredItems)
						.OnGenerateRow(this, &SLabelCollection::ListView_OnGenerateRow)
						.OnContextMenuOpening(this, &SLabelCollection::ListView_OnContextMenuOpening)
						.OnItemScrolledIntoView(this, &SLabelCollection::ListView_OnItemScrolledIntoView)
						.OnMouseButtonDoubleClick(this, &SLabelCollection::ListView_OnMouseButtonDoubleClick)
						.HeaderRow
						(
							SNew(SHeaderRow)
							+ SHeaderRow::Column(FName("Labels"))
							.FillWidth(0.5f)
							.DefaultLabel(LOCTEXT("Header_Label", "Labels"))
							+ SHeaderRow::Column(FName("Type"))
							.FillWidth(0.5f)
							.DefaultLabel(LOCTEXT("Header_Type", "Type"))
						)
				]
		];

		RequestRepopulateListData();
		BindCommands();
	}

	void SLabelCollection::Tick(const FGeometry& AllocatedGeometry, const double InCurrentTime, const float InDeltaTime)
	{
		RepopulateListDataIfNeeded();
	}
	
	FReply SLabelCollection::OnKeyDown(const FGeometry& MyGeometry, const FKeyEvent& InKeyEvent)
	{
		if (CommandList->ProcessCommandBindings(InKeyEvent))
		{
			return FReply::Handled();
		}

		return FReply::Unhandled();
	}

	TSharedRef<ITableRow> SLabelCollection::ListView_OnGenerateRow(FListItemPtr InItem, const TSharedRef<STableViewBase>& OwnerTable)
	{
		return SNew(SLabelCollectionRow, OwnerTable)
		.Item(InItem)
		.FilterText_Lambda([this]()
		{
			return SearchText;
		});
	}

	TSharedPtr<SWidget> SLabelCollection::ListView_OnContextMenuOpening()
	{
		FMenuBuilder MenuBuilder(true, CommandList.ToSharedRef());

		const bool bIsLabelSelected = !ListView->GetSelectedItems().IsEmpty();

		MenuBuilder.AddMenuEntry(
			LOCTEXT("AddLabel_Label", "Add Label"),
			LOCTEXT("AddLabel_Description", "Add a new label"),
			FSlateIcon(FAppStyle::GetAppStyleSetName(), "Icons.Plus"),
			FUIAction(
				FExecuteAction::CreateSP(this, &SLabelCollection::HandleAddLabel)
			));

		if (bIsLabelSelected)
		{
			MenuBuilder.AddMenuEntry(FGenericCommands::Get().Rename);
			MenuBuilder.AddMenuEntry(FGenericCommands::Get().Delete);
		}

		return MenuBuilder.MakeWidget();
	}

	void SLabelCollection::ListView_OnItemScrolledIntoView(FListItemPtr InItem, const TSharedPtr<ITableRow>& InWidget)
	{
		if (InItem == ItemToRename)
		{
			ItemToRename->OnRequestRename.ExecuteIfBound();
			ItemToRename = nullptr;
		}
	}

	void SLabelCollection::ListView_OnMouseButtonDoubleClick(FListItemPtr InItem)
	{
		InItem->OnRequestRename.ExecuteIfBound();
	}

	void SLabelCollection::HandleAddLabel()
	{
		SearchText = FText();
		
		const FScopedTransaction Transaction(LOCTEXT("AddLabel", "Set Label"));

		const FText DefaultLabelFormat = LOCTEXT("DefaultLabel", "NewLabel_{0}");

		int32 Suffix = 0;
		FName LabelName = FName(FText::Format(DefaultLabelFormat, Suffix).ToString());
		while (LabelCollection->HasLabel(LabelName))
		{
			++Suffix;
			LabelName = FName(FText::Format(DefaultLabelFormat, Suffix).ToString());
		}

		// Call to AddLabel causes OnLabelsChanged to be fired which requests list data repopulate
		const bool bSuccess = LabelCollection->AddLabel(LabelName, FBoneTransformAnimationAttribute::StaticStruct());
		check(bSuccess);

		// Immediately repopulate instead of waiting on next Tick so we can access new FListItemPtr
		RepopulateListDataIfNeeded();

		const FListItemPtr* const LabelItem = ListItems.FindByPredicate([LabelName](const FListItemPtr& InItem)
		{
			return InItem->Label.FindName() == LabelName;
		});
		check(LabelItem);

		ItemToRename = *LabelItem;
		ListView->RequestScrollIntoView(*LabelItem);
	}

	void SLabelCollection::HandleRenameLabel()
	{
		const TArray<FListItemPtr> SelectedItems = ListView->GetSelectedItems();
		if (!SelectedItems.IsEmpty())
		{
			FListItemPtr LabelItem = SelectedItems[0];

			ItemToRename = LabelItem;
			ListView->RequestScrollIntoView(LabelItem);
		}
	}

	void SLabelCollection::HandleRemoveLabel()
	{
		const TArray<FListItemPtr> SelectedItems = ListView->GetSelectedItems();
		if (!SelectedItems.IsEmpty())
		{
			const FScopedTransaction Transaction(LOCTEXT("RemoveLabel", "Remove Label"));

			const bool bSuccess = LabelCollection->RemoveLabel(SelectedItems[0]->Label.LabelGuid);
			check(bSuccess);
		}
	}

	void SLabelCollection::RepopulateListDataIfNeeded()
	{
		if (!bListDirty)
		{
			return;
		}
	
		ListItems.Reset();

		for (const FUAFLabel& Label : LabelCollection->GetLabels())
		{
			FListItemPtr LabelItem = MakeShared<FListItem>();
			LabelItem->Label = FUAFLabelReference(LabelCollection.Get(), Label.Guid);
			LabelItem->OnRenamed = FListItem::FOnRenamed::CreateSP(this, &SLabelCollection::HandleItemRenamed);
			LabelItem->CanRenameTo = FListItem::FCanRenameTo::CreateSP(this, &SLabelCollection::CanRenameItem);
			LabelItem->OnTypeChanged = TDelegate<void(const FUAFLabelReference, const UScriptStruct*)>::CreateSP(this, &SLabelCollection::HandleChangeLabelType);

			ListItems.Add(MoveTemp(LabelItem));
		}

		ApplySearchFilter();

		ListView->RebuildList();
		
		bListDirty = false;
	}
	
	void SLabelCollection::RequestRepopulateListData()
	{
		bListDirty = true;
	}

	void SLabelCollection::BindCommands()
	{
		CommandList = MakeShareable(new FUICommandList);

		CommandList->MapAction(
			FGenericCommands::Get().Rename,
			FExecuteAction::CreateSP(this, &SLabelCollection::HandleRenameLabel)
		);
		CommandList->MapAction(
			FGenericCommands::Get().Delete,
			FExecuteAction::CreateSP(this, &SLabelCollection::HandleRemoveLabel)
		);
	}

	void SLabelCollection::HandleItemRenamed(const FUAFLabelReference InLabel, const FName NewLabel)
	{
		if (InLabel.FindName() != NewLabel)
		{
			const FScopedTransaction Transaction(LOCTEXT("RenameLabel", "Rename Label"));
			
			const bool bSuccess = LabelCollection->RenameLabel(InLabel.LabelGuid, NewLabel);
			check(bSuccess);
		}
	}

	bool SLabelCollection::CanRenameItem(const FUAFLabelReference InLabel, const FName NewLabel) const
	{
		return !LabelCollection->HasLabel(NewLabel);
	}

	void SLabelCollection::HandleChangeLabelType(const FUAFLabelReference InLabel, const UScriptStruct* NewType)
	{
		const FScopedTransaction Transaction(LOCTEXT("SetLabelType", "Set Label Type"));
	
		LabelCollection->SetLabelType(InLabel.LabelGuid, NewType);
	}
	
	void SLabelCollection::ApplySearchFilter()
	{
		const FString SearchString = SearchText.ToString();

		FilteredItems = ListItems.FilterByPredicate([&](const FListItemPtr ListItem)
		{
			return ListItem->Label.FindName().ToString().Contains(SearchString, ESearchCase::Type::IgnoreCase);
		});

		ListView->RequestListRefresh();
	}

	void SLabelCollection::HandleLabelsChanged()
	{
		bListDirty = true;
	}
}

#undef LOCTEXT_NAMESPACE