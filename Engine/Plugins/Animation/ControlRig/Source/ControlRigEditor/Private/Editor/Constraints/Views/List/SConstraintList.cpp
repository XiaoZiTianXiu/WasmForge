// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "SConstraintList.h"

#include "ControlRigEditorStyle.h"
#include "Editor/Constraints/Commands/CommandTooltipUtils.h"
#include "Editor/Constraints/Commands/ControlRigConstraintsCommands.h"
#include "Editor/Constraints/ViewModels/BakeConstraintsViewModel.h"
#include "Editor/Constraints/ViewModels/ConstraintsDetailsViewModel.h"
#include "Editor/Constraints/ViewModels/List/ConstraintListItem.h"
#include "Editor/Constraints/ViewModels/List/ConstraintsListViewModel.h"
#include "Editor/Constraints/Views/Bake/BakeViewUtils.h"
#include "Transform/TransformConstraint.h"
#include "Framework/MultiBox/MultiBoxBuilder.h"
#include "Input/DragAndDrop.h"
#include "SConstraintListRow.h"
#include "Styling/AppStyle.h"
#include "Templates/UnrealTemplate.h"
#include "Widgets/Images/SImage.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SComboButton.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SSplitter.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SToolTip.h"
#include "Widgets/Text/STextBlock.h"

#define LOCTEXT_NAMESPACE "SConstraintList"

namespace UE::ControlRigEditor::ConstraintListDetail
{
/** The overflow policy trades the tail of the label for an ellipsis once the row is too narrow to show them all in full. */
static TSharedRef<SWidget> MakeLabelText(const FText& InLabel, ETextOverflowPolicy InPolicy)
{
	return SNew(STextBlock)
		.Font(FAppStyle::GetFontStyle("PropertyWindow.NormalFont"))
		.OverflowPolicy(InPolicy)
		.Text(InLabel);
}

/** Label for one of the bake row's buttons. The shared content height makes every button in the row equally tall. */
static TSharedRef<SWidget> MakeButtonLabel(const FText& InLabel, ETextOverflowPolicy InPolicy = ETextOverflowPolicy::Ellipsis)
{
	return SNew(SBox)
		.HeightOverride(FControlRigEditorStyle::Get().GetFloat("ControlRig.Constraints.BakeButtonContentHeight"))
		.VAlign(VAlign_Center)
		[
			MakeLabelText(InLabel, InPolicy)
		];
}

/** As MakeButtonLabel, with the bake icon ahead of the label so the row's primary action is recognisable at a glance. */
static TSharedRef<SWidget> MakeBakeButtonLabel(const FText& InLabel)
{
	return SNew(SBox)
		.HeightOverride(FControlRigEditorStyle::Get().GetFloat("ControlRig.Constraints.BakeButtonContentHeight"))
		.VAlign(VAlign_Center)
		[
			SNew(SHorizontalBox)

			+SHorizontalBox::Slot()
			.AutoWidth()
			.VAlign(VAlign_Center)
			.Padding(0.f, 0.f, 4.f, 0.f)
			[
				SNew(SImage)
				.Image(FAppStyle::GetBrush("Sequencer.Bake"))
				.ColorAndOpacity(FSlateColor::UseForeground())
			]

			+SHorizontalBox::Slot()
			.VAlign(VAlign_Center)
			[
				MakeLabelText(InLabel, ETextOverflowPolicy::Ellipsis)
			]
		];
}
}

namespace UE::ControlRigEditor
{
void SConstraintList::Construct(
	const FArguments& InArgs,
	const TSharedRef<FConstraintsListViewModel>& InListViewModel,
	const TSharedRef<FConstraintsDetailsViewModel>& InDetailsViewModel,
	const TSharedRef<FBakeConstraintsViewModel>& InBakeViewModel,
	const TSharedRef<FConstraintsViewportSelectionViewModel>& InViewportSelectionViewModel
	)
{
	ListViewModel = InListViewModel;
	ListViewModel->OnListChanged().AddSP(this, &SConstraintList::OnListChanged);

	DetailsViewModel = InDetailsViewModel;
	DetailsViewModel->OnDetailsViewObjectsChanged().AddSP(this, &SConstraintList::OnEditedObjectsChanged);

	BakeViewModel = InBakeViewModel;

	ViewportSelectionViewModel = InViewportSelectionViewModel;

	OnRequestShowDelegate = InArgs._OnRequestShow;

	ChildSlot
	[
		SNew(SVerticalBox)

		+SVerticalBox::Slot()
		.AutoHeight()
		[
			CreateSelectionWidgetRow()
		]

		+SVerticalBox::Slot()
		.FillHeight(1.f)
		.Padding(0.f, 2.f, 0.f, 0.f)
		[
			SNew(SBorder)
			.BorderImage(FControlRigEditorStyle::Get().GetBrush("ControlRig.Constraints.ListBackground"))
			.Padding(2.f)
			[
				CreateConstraintListView()
			]
		]

		// Right aligning the row keeps the buttons hugging the right edge, and hands them the full width - which is what
		// makes them shrink and their labels ellipsize - as soon as it no longer fits them all.
		+SVerticalBox::Slot()
		.AutoHeight()
		.HAlign(HAlign_Right)
		.Padding(0.f, 4.f, 0.f, 0.f)
		[
			CreateButtonRow()
		]
	];
}

TSharedRef<SWidget> SConstraintList::CreateSelectionWidgetRow()
{
	return // Mimic a details panel "name"/"value" row.
		SNew(SSplitter)
		.Style(FAppStyle::Get(), "DetailsView.Splitter")
		.PhysicalSplitterHandleSize(1.0f)
		.HitDetectionSplitterHandleSize(5.0f)

		// Name slot. Matches the details panel's default name/value split (name = 1 - value column width).
		+ SSplitter::Slot()
		.Value(0.4f)
		[
			SNew(SHorizontalBox)

			+ SHorizontalBox::Slot()
			.AutoWidth()
			.HAlign(HAlign_Left)
			.VAlign(VAlign_Center)
			.Padding(2.0f, 0.0f, 0.0f, 0.0f)
			[
				SNew(SBox)
				.WidthOverride(14.0f)
			]

			+ SHorizontalBox::Slot()
			.VAlign(VAlign_Center)
			.Padding(2.0f, 0.0f, 0.0f, 0.0f)
			[
				SNew(STextBlock)
				.Font(FAppStyle::GetFontStyle("PropertyWindow.NormalFont"))
				.Text(LOCTEXT("ShowLabel", "Show"))
			]
		]

		// Value slot. Matches the details panel's default value column width (FDetailColumnSizeData).
		+ SSplitter::Slot()
		.Value(0.6f)
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot()
			.VAlign(VAlign_Center)
			.Padding(4.f, 0.f)
			[
				CreateSelectionComboButton()
			]
		];
}

TSharedRef<SWidget> SConstraintList::CreateSelectionComboButton()
{
	return SNew(SComboButton)
		.OnGetMenuContent_Lambda([this]()
		{
			FMenuBuilder MenuBuilder(true, nullptr);
				
			MenuBuilder.BeginSection("Constraints");
			for (int32 Index = 0; Index < static_cast<int32>(EShowConstraints::Count); ++Index)
			{
				const EShowConstraints Constraints = static_cast<EShowConstraints>(Index);
				FUIAction ItemAction(FExecuteAction::CreateSP(this, &SConstraintList::OnSelectShowConstraints, Constraints));
				const TAttribute<FText> Text = ListViewModel->GetShowConstraintsText(Constraints);
				const TAttribute<FText> Tooltip = ListViewModel->GetShowConstraintsTooltip(Constraints);
				MenuBuilder.AddMenuEntry(Text, Tooltip, FSlateIcon(), ItemAction);
			}
			MenuBuilder.EndSection();

			return MenuBuilder.MakeWidget();
		})
		.ButtonContent()
		[
			SNew(SHorizontalBox)

			+SHorizontalBox::Slot()
			[
				SNew(STextBlock)
				.Text_Lambda([this](){ return ListViewModel->GetShowConstraintsName(); })
				.ToolTipText_Lambda([this]() { return ListViewModel->GetShowConstraintsTooltip(); })
			]
		];
}

TSharedRef<SWidget> SConstraintList::CreateConstraintListView()
{
	return SAssignNew(ListView, SListView<TSharedPtr<FConstraintListItem>>)
		.SelectionMode(ESelectionMode::Multi)
		.ListItemsSource(&ListViewModel->GetListItems())
		.OnGenerateRow(this, &SConstraintList::OnGenerateRow)
		.OnSelectionChanged(this, &SConstraintList::OnListViewSelectionChanged);
}

TSharedRef<SWidget> SConstraintList::CreateButtonRow()
{
	// Each button starts out as wide as its label and only gives width up - ellipsizing its label - once the row runs
	// out of room, at which point they all shrink together rather than the last ones dropping off the edge.
	return SNew(SHorizontalBox)

		+ SHorizontalBox::Slot()
		.FillContentWidth(1.f)
		[
			CreateCompensateKeyButton()
		]

		+ SHorizontalBox::Slot()
		.FillContentWidth(1.f)
		.Padding(4.f, 0.f, 0.f, 0.f)
		[
			CreateCompensateAllKeysButton()
		]

		+ SHorizontalBox::Slot()
		.FillContentWidth(1.f)
		.Padding(4.f, 0.f, 0.f, 0.f)
		[
			CreateBakeButtons()
		];
}

TSharedRef<SWidget> SConstraintList::CreateCompensateKeyButton()
{
	return SNew(SButton)
		.ButtonStyle(&FControlRigEditorStyle::Get().GetWidgetStyle<FButtonStyle>("ControlRig.Constraints.BakeButton"))
		// The style already pads the label; adding the button's default padding on top would make the row taller.
		.ContentPadding(FMargin(0.f))
		.ToolTipText(this, &SConstraintList::GetCompensateKeyToolTipText)
		.IsEnabled(this, &SConstraintList::CanCompensate)
		.OnClicked_Lambda([this]
		{
			CompensateKey();
			return FReply::Handled();
		})
		[
			ConstraintListDetail::MakeButtonLabel(LOCTEXT("CompensateKey", "Compensate Key"), ETextOverflowPolicy::MiddleEllipsis)
		];
}

TSharedRef<SWidget> SConstraintList::CreateCompensateAllKeysButton()
{
	return SNew(SButton)
		.ButtonStyle(&FControlRigEditorStyle::Get().GetWidgetStyle<FButtonStyle>("ControlRig.Constraints.BakeButton"))
		.ContentPadding(FMargin(0.f))
		.ToolTipText(this, &SConstraintList::GetCompensateAllKeysToolTipText)
		.IsEnabled(this, &SConstraintList::CanCompensate)
		.OnClicked_Lambda([this]
		{
			CompensateAllKeys();
			return FReply::Handled();
		})
		[
			// Name is long. Place ellipsis in middle so user can distinguish the other entry more easily.
			ConstraintListDetail::MakeButtonLabel(LOCTEXT("CompensateAll", "Compensate All"), ETextOverflowPolicy::MiddleEllipsis)
		];
}

TSharedRef<SWidget> SConstraintList::CreateBakeButtons()
{
	const TSharedPtr<FUICommandInfo> BakeCommand = FControlRigConstraintsCommands::Get().Bake;
	const TAttribute<FText> BakeToolTipText(this, &SConstraintList::GetBakeToolTipText);

	// The two halves share an edge: the button's style rounds its left corners only, the combo's style its right ones.
	return SNew(SHorizontalBox)

		+ SHorizontalBox::Slot()
		.FillContentWidth(1.f)
		[
			SNew(SButton)
			.ButtonStyle(&FControlRigEditorStyle::Get().GetWidgetStyle<FButtonStyle>("ControlRig.Constraints.BakeSplitButton"))
			// The style already pads the label; adding the button's default padding on top would make the row taller.
			.ContentPadding(FMargin(0.f))
			// Surfaces the Bake shortcut on the button performing the same action.
			.ToolTip(CreateToolTip(BakeToolTipText, BakeCommand))
			.IsEnabled_Lambda([this]{ return BakeViewModel->CanBake(); })
			.OnClicked_Lambda([this]
			{
				BakeViewModel->Bake();
				return FReply::Handled();
			})
			[
				ConstraintListDetail::MakeBakeButtonLabel(BakeCommand->GetLabel())
			]
		]

		// Left without button content, the combo shows nothing but its style's vertical ellipsis.
		+ SHorizontalBox::Slot()
		.AutoWidth()
		[
			SNew(SComboButton)
			.ComboButtonStyle(&FControlRigEditorStyle::Get().GetWidgetStyle<FComboButtonStyle>("ControlRig.Constraints.BakeSettingsComboButton"))
			.ToolTipText(LOCTEXT("BakeSettingsTooltip", "Edit the settings the bake uses."))
			.OnGetMenuContent(FOnGetContent::CreateSPLambda(this, [this]{ return CreateBakeSettingsMenu(BakeViewModel.ToSharedRef()); }))
		];
}

bool SConstraintList::CanCompensate() const
{
	return ListView.IsValid() && ListViewModel->CanCompensate(ListView->GetSelectedItems());
}

void SConstraintList::CompensateKey()
{
	ListViewModel->CompensateKey(ListView->GetSelectedItems());
}

void SConstraintList::CompensateAllKeys()
{
	ListViewModel->CompensateAllKeys(ListView->GetSelectedItems());
}

FText SConstraintList::GetCompensateKeyToolTipText() const
{
	return CanCompensate()
		? LOCTEXT("CompensateKeyTooltip", "Compensate the selected constraints' transform key at the current time.")
		: LOCTEXT("CompensateKeyUnavailableTooltip", "Select one or more constraints with a dynamic offset to compensate first.");
}

FText SConstraintList::GetCompensateAllKeysToolTipText() const
{
	return CanCompensate()
		? LOCTEXT("CompensateAllKeysTooltip", "Compensate all of the selected constraints' transform keys.")
		: LOCTEXT("CompensateAllKeysUnavailableTooltip", "Select one or more constraints with a dynamic offset to compensate first.");
}

FText SConstraintList::GetBakeToolTipText() const
{
	return BakeViewModel->CanBake()
		? LOCTEXT("BakeTooltip", "Bake the selected constraints into the level sequence using the bake settings.")
		: LOCTEXT("BakeNoSelectionTooltip", "Select one or more constraints to bake first.");
}

TSharedRef<ITableRow> SConstraintList::OnGenerateRow(TSharedPtr<FConstraintListItem> InItem, const TSharedRef<STableViewBase>& OwnerTable)
{
	return SNew(SConstraintListRow, OwnerTable, InItem, ListViewModel, ViewportSelectionViewModel)
		.IsSelected_Lambda([this, InItem]()
		{
			return ListView.IsValid() && ListView->IsItemSelected(InItem);
		})
		.OnCanAcceptDrop(this, &SConstraintList::OnRowCanAcceptDrop)
		.OnAcceptDrop(this, &SConstraintList::OnRowAcceptDrop)
		.OnDeleteItem(this, &SConstraintList::OnDeleteRowItem);
}

void SConstraintList::OnDeleteRowItem(const TSharedPtr<FConstraintListItem>& InItem)
{
	ListViewModel->DeleteConstraints({ InItem });
}

TOptional<EItemDropZone> SConstraintList::OnRowCanAcceptDrop(const FDragDropEvent& DragDropEvent, EItemDropZone DropZone, TSharedPtr<FConstraintListItem> TargetItem)
{
	const TSharedPtr<FConstraintListItemDragDropOp> Operation = DragDropEvent.GetOperationAs<FConstraintListItemDragDropOp>();
	if (!Operation.IsValid() || !Operation->GetItem().IsValid())
	{
		return TOptional<EItemDropZone>();
	}

	// Reordering only happens between rows, so collapse "onto" to "above".
	return DropZone == EItemDropZone::OntoItem ? EItemDropZone::AboveItem : DropZone;
}

FReply SConstraintList::OnRowAcceptDrop(const FDragDropEvent& DragDropEvent, EItemDropZone DropZone, TSharedPtr<FConstraintListItem> TargetItem)
{
	const TSharedPtr<FConstraintListItemDragDropOp> Operation = DragDropEvent.GetOperationAs<FConstraintListItemDragDropOp>();
	if (!Operation.IsValid() || !Operation->GetItem().IsValid())
	{
		return FReply::Unhandled();
	}

	int32 TargetIndex = ListViewModel->GetListItems().IndexOfByKey(TargetItem);
	if (TargetIndex == INDEX_NONE)
	{
		return FReply::Unhandled();
	}

	if (DropZone == EItemDropZone::BelowItem)
	{
		++TargetIndex;
	}

	ListViewModel->MoveConstraintToIndex(Operation->GetItem(), TargetIndex);
	return FReply::Handled();
}

FReply SConstraintList::OnKeyDown(const FGeometry& MyGeometry, const FKeyEvent& InKeyEvent)
{
	if (InKeyEvent.GetKey() == EKeys::Escape)
	{
		ListView->ClearSelection();
		// ClearSelection() broadcasts with ESelectInfo::Direct, which OnListViewSelectionChanged ignores, so the
		// cleared selection never reaches the view model and the viewport highlights are left behind. Notify an
		// empty selection explicitly (as a normal full deselect would) so the visualized constraints clear too.
		ListViewModel->NotifySelectionChange(TArray<TWeakObjectPtr<UTickableConstraint>>());
		return FReply::Handled();
	}
	
	if (InKeyEvent.GetKey() == EKeys::Delete)
	{
		ListViewModel->DeleteConstraints(ListView->GetSelectedItems());
		return FReply::Handled();
	}

	return SCompoundWidget::OnKeyDown(MyGeometry, InKeyEvent);
}

void SConstraintList::OnListChanged()
{
	if (!ListView.IsValid())
	{
		return;
	}

	ListView->RequestListRefresh();

	// Select (and scroll to) the constraints the view model flagged, e.g. just-created or a just-reordered one.
	const TArray<TSharedPtr<FConstraintListItem>> ItemsToSelect = ListViewModel->GetItemsToSelect();
	if (!ItemsToSelect.IsEmpty())
	{
		ListView->ClearSelection();
		ListView->SetItemSelection(ItemsToSelect, true, ESelectInfo::Direct);
		ListView->RequestScrollIntoView(ItemsToSelect[0]);
		
		OnRequestShowDelegate.ExecuteIfBound();
	}
}

void SConstraintList::OnListViewSelectionChanged(TSharedPtr<FConstraintListItem> InItem, ESelectInfo::Type InSelectInfo)
{
	// The bake actions all operate on the selection, so keep the bake view model's items in step with it.
	BakeViewModel->SetItemsToBake(ListView->GetSelectedItems());

	// Direct selection is the view model driving the list (e.g. from a highlight sync); reporting it back would echo.
	if (InSelectInfo != ESelectInfo::Direct)
	{
		TArray<TWeakObjectPtr<UTickableConstraint>> SelectedConstraints;
		for (const TSharedPtr<FConstraintListItem>& Item : ListView->GetSelectedItems())
		{
			SelectedConstraints.Add(Item->Constraint);
		}

		ListViewModel->NotifySelectionChange(SelectedConstraints);
	}

	if (!bIsSyncingSelection)
	{
		const TGuardValue<bool> SyncGuard(bIsSyncingSelection, true);

		DetailsViewModel->ClearEditedConstraints();
		for (const TSharedPtr<FConstraintListItem>& Item : ListView->GetSelectedItems())
		{
			DetailsViewModel->AddEditedConstraint(Cast<UTickableTransformConstraint>(Item->Constraint.Get()));
		}
	}
}

void SConstraintList::OnSelectShowConstraints(EShowConstraints InShowConstraints)
{
	ListViewModel->SetShowConstraints(InShowConstraints);
}

void SConstraintList::OnEditedObjectsChanged()
{
	if (bIsSyncingSelection || !ListView.IsValid())
	{
		return;
	}

	// The edited set no longer reflects this list's selection (e.g. it reverted to the creation defaults), so drop the stale highlight.
	if (!DetailsViewModel->IsEditingSelectedObjects())
	{
		const TGuardValue<bool> SyncGuard(bIsSyncingSelection, true);
		ListView->ClearSelection();
	}
}
}

#undef LOCTEXT_NAMESPACE