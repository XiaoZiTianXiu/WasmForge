// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "SLoreRestoreAsLatest.h"
#include "ISourceControlModule.h"
#include "SLoreSourceControlBranchHistoryListRow.h"
#include "Brushes/SlateDynamicImageBrush.h"
#include "Styling/AppStyle.h"
#include "Styling/StyleColors.h"
#include "RevisionControlStyle/RevisionControlStyle.h"
#include "Widgets/SWindow.h"
#include "Widgets/Layout/SUniformGridPanel.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SHyperlink.h"
#include "Widgets/Text/SRichTextBlock.h"
#include "Widgets/Views/SListView.h"
#include "Framework/Application/SlateApplication.h"
#include "SPrimaryButton.h"

#define LOCTEXT_NAMESPACE "SLoreSourceControlConflict"

void SLoreRestoreAsLatestWidget::Construct(const FArguments& InArgs)
{
	ParentFrame = InArgs._ParentWindow;
	Controller = InArgs._Controller;
	Items = InArgs._Items;
	RepositoryRoot = InArgs._RepositoryRoot;

	FText Message = LOCTEXT("DialogText", "All changes in the following revisions will be set aside. They will be accessible only through the Branch History.\r\n\r\n"
	"Other team members will need to sync to the new latest revision, and they may lose work in progress. Consider coordinating with your team before you continue.");

	TSharedPtr<SHeaderRow> ListViewHeaderRow;
	ListViewHeaderRow = SNew(SHeaderRow)
	.Style(&FAppStyle::Get().GetWidgetStyle<FHeaderRowStyle>("TableView.Header"));

	ListViewHeaderRow->AddColumn(
		SHeaderRow::Column(SLoreSourceControlBranchHistoryWidgetDefs::ColumnID_SequenceLabel)
		.DefaultLabel(LOCTEXT("ColumnLabel_Sequence", "No."))
		.FixedWidth(85.f)
		.HeaderContentPadding(FMargin(32.0f, 0.0f, 0.0f, 0.0f))
		.VAlignCell(VAlign_Top)
	);

	ListViewHeaderRow->AddColumn(
		SHeaderRow::Column(SLoreSourceControlBranchHistoryWidgetDefs::ColumnID_DetailsLabel)
		.DefaultLabel(LOCTEXT("ColumnLabel_Details", "Details"))
	);

	TSharedPtr<SHorizontalBox> ButtonsBox = SNew(SHorizontalBox)			// Buttons definition
	+ SHorizontalBox::Slot()
	.AutoWidth()
	.Padding(5, 0)
	[
		SNew(SButton)
		.Text(LOCTEXT("RestoreAsLatestButton", "Restore as Latest"))
		.IsEnabled_Lambda([this]()
		{
			return MultiLineTextBox->GetText().ToString().Len() > 0;
		})
		.OnClicked(this, &SLoreRestoreAsLatestWidget::RestoreClicked)
	]
	+ SHorizontalBox::Slot()
	.AutoWidth()
	.Padding(5, 0)
	[
		SAssignNew(CancelButton, SPrimaryButton)
		.Text(LOCTEXT("CloseButton", "Close"))
		.OnClicked(this, &SLoreRestoreAsLatestWidget::CancelClicked)
	];

	TSharedPtr<SVerticalBox> Contents;

	ChildSlot																// Container panel
	[
		SNew(SBorder)
		.BorderImage(FAppStyle::GetBrush("ToolPanel.GroupBorder"))
		.Padding(16.f)
		[
			SAssignNew(Contents, SVerticalBox)
		]
	];

	Contents->AddSlot()														// Main message panel
	.AutoHeight()
	[
		SNew(SHorizontalBox)
		+ SHorizontalBox::Slot()
		.AutoWidth()
		.VAlign(VAlign_Top)
		.HAlign(HAlign_Left)
		.Padding(FMargin(0.0f, 0.0f, 16.0f, 0.0f))
		[
			SNew(SImage)
			.Image(FRevisionControlStyleManager::Get().GetBrush("RevisionControl.Promote.Large"))
		]
		+SHorizontalBox::Slot()
		.VAlign(VAlign_Center)
		[
			SNew(SRichTextBlock)
			.DecoratorStyleSet(&FAppStyle::Get())
			.Text(Message)
			.AutoWrapText(true)
		]
	];

	Contents->AddSlot()														// Revisions List
	.Padding(0.0f, 16.0f, 0.0f, 0.0f)
	.AutoHeight()
	[
		SNew(SBorder)
		.Visibility_Lambda([this]() -> EVisibility
		{
			return Items.Num() > 0 ? EVisibility::Visible : EVisibility::Collapsed;
		})
		[
			SNew(SBox)
			.HeightOverride(400.0f)
			.WidthOverride(800.0f)
			[
				SNew(SVerticalBox)
				+ SVerticalBox::Slot()
				.FillHeight(1.f)
				.Padding(0.f)
				[
					SAssignNew(ListView, SListView<TSharedPtr<FLoreSourceControlBranchHistoryData>>)
					.ListItemsSource(&Items)
					.OnGenerateRow(this, &SLoreRestoreAsLatestWidget::OnGenerateRowForList)
					.HeaderRow(ListViewHeaderRow)
					.SelectionMode(ESelectionMode::Single)
				]
			]
		]
	];

	Contents->AddSlot()														// Description label
	.Padding(0.0f, 8.0f, 0.0f, 0.0f)
	.AutoHeight()
	[
		SNew(SHorizontalBox)
		+SHorizontalBox::Slot()
		.AutoWidth()
		.HAlign(HAlign_Left)
		[
			SNew(STextBlock)
			.Text(LOCTEXT("DescriptionLabel", "Description"))
		]
		+ SHorizontalBox::Slot()
		.AutoWidth()
		.HAlign(HAlign_Left)
		[
			SNew(STextBlock)
			.Text(LOCTEXT("RequiredLabel", " required*"))
			.ColorAndOpacity(FLinearColor::Red)
			.Visibility_Lambda([this]()
			{
				return (MultiLineTextBox->GetText().ToString().Len() > 0) ? EVisibility::Collapsed : EVisibility::Visible;
			})
		]
	];

	Contents->AddSlot()														// Description text box
	.Padding(0.0f, 8.0f, 0.0f, 0.0f)
	.AutoHeight()
	[
		SNew(SBox)
		.HeightOverride(150.f)
		.WidthOverride(520.f)
		[
			SAssignNew(MultiLineTextBox, SMultiLineEditableTextBox)
			.Text(FText::Format(LOCTEXT("DescriptionHintText", "[Restored Revision {0} as latest] "), Controller->GetLocalSnapshotSequence(RepositoryRoot)))
		]
	];
	

	Contents->AddSlot()														// Buttons box
	.Padding(0.0f, 16.0f, 0.0f, 0.0f)
	.AutoHeight()
	.HAlign(HAlign_Right)
	.VAlign(VAlign_Bottom)
	[
		ButtonsBox.ToSharedRef()
	];

	if (FSlateApplication::IsInitialized())
	{
		ModalTickHandle = FSlateApplication::Get().GetOnModalLoopTickEvent().AddSP(this, &SLoreRestoreAsLatestWidget::ModalTick);
	}
}

SLoreRestoreAsLatestWidget::~SLoreRestoreAsLatestWidget()
{
	if (FSlateApplication::IsInitialized())
	{
		if (ModalTickHandle.IsValid())
		{
			FSlateApplication::Get().GetOnModalLoopTickEvent().Remove(ModalTickHandle);
			ModalTickHandle.Reset();
		}
	}
}

void SLoreRestoreAsLatestWidget::ModalTick(float InDeltaTime)
{
	if (ISourceControlModule::Get().IsEnabled())
	{
		ISourceControlModule::Get().GetProvider().Tick();
	}
}

TSharedRef<ITableRow> SLoreRestoreAsLatestWidget::OnGenerateRowForList(TSharedPtr<FLoreSourceControlBranchHistoryData> InItem, const TSharedRef<STableViewBase>& OwnerTable)
{
	TSharedRef<ITableRow> Row = SNew(SLoreSourceControlBranchHistoryListRow, OwnerTable)
		.Controller(Controller)
		.Item(InItem)
		.PreviewMode(true)
		.RepositoryRootOverride(RepositoryRoot);

	return Row;
}

FReply SLoreRestoreAsLatestWidget::RestoreClicked()
{
	DialogResult = ERestoreAsLatestResults::RESTOREASLATEST_OK;

	ParentFrame.Pin()->RequestDestroyWindow();

	return FReply::Handled();
}

FReply SLoreRestoreAsLatestWidget::CancelClicked()
{
	DialogResult = ERestoreAsLatestResults::RESTOREASLATEST_CANCEL;

	ParentFrame.Pin()->RequestDestroyWindow();

	return FReply::Handled();
}

FReply SLoreRestoreAsLatestWidget::OnKeyDown(const FGeometry& MyGeometry, const FKeyEvent& InKeyEvent)
{
	if ((InKeyEvent.GetKey() == EKeys::Escape && CancelButton.IsValid()))
	{
		return CancelClicked();
	}

	return FReply::Unhandled();
}

#undef LOCTEXT_NAMESPACE
