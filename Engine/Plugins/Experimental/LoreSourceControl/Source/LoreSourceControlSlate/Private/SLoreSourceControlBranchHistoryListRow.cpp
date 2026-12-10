// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "SLoreSourceControlBranchHistoryListRow.h"
#include "LoreSourceControlStyle.h"
#include "RevisionControlStyle/RevisionControlStyle.h"
#include "Styling/StyleColors.h"
#include "Misc/PackageName.h"
#include "SAvatar.h"
#include "Widgets/SClassPill.h"
#include "Widgets/SOverlay.h"
#include "Widgets/SToolTip.h"
#include "Widgets/Images/SImage.h"
#include "Widgets/Images/SThrobber.h"
#include "Widgets/Layout/SScrollBox.h"
#include "Widgets/Layout/SSpacer.h"
#include "Widgets/Layout/SWidgetSwitcher.h"
#include "Widgets/Input/SHyperlink.h"
#include "Widgets/Text/SMultiLineEditableText.h"
#include "Framework/MultiBox/MultiBoxBuilder.h"
#include "Framework/Application/SlateApplication.h"
#include "HAL/PlatformApplicationMisc.h"
#include "ToolMenu.h"
#include "ToolMenus.h"

#define LOCTEXT_NAMESPACE "SLoreSourceControlBranchHistory"

/** SAffectedFilesToolTip */

class SAffectedFilesToolTip : public SToolTip
{
public:
	SLATE_BEGIN_ARGS(SAffectedFilesToolTip) {}
		SLATE_ATTRIBUTE(int32, NumModified)
		SLATE_ATTRIBUTE(int32, NumAdded)
		SLATE_ATTRIBUTE(int32, NumRemoved)
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs)
	{
		NumModified = InArgs._NumModified;
		NumAdded = InArgs._NumAdded;
		NumRemoved = InArgs._NumRemoved;

		SToolTip::Construct(
			SToolTip::FArguments()
			.TextMargin(1.0f)
			.BorderImage(FAppStyle::GetBrush("ContentBrowser.TileViewTooltip.ToolTipBorder"))
		);
	}

	// IToolTip interface
	virtual bool IsEmpty() const override
	{
		return (NumModified.Get() == 0) && (NumAdded.Get() == 0) && (NumRemoved.Get() == 0);
	}

	virtual void OnOpening() override
	{
		TSharedPtr<SHorizontalBox> ContentsWidget = SNew(SHorizontalBox);

		if (NumModified.Get() > 0)
		{
			ContentsWidget->AddSlot()
			.AutoWidth()
			.Padding(8.f, 4.f, 0.f, 4.f)
			[
				SNew(SImage)
				.Image(FRevisionControlStyleManager::Get().GetBrush("RevisionControl.BranchHistory.ToolTip.Modified"))
			];
			ContentsWidget->AddSlot()
			.AutoWidth()
			.Padding(4.f, 4.f, 8.f, 4.f)
			[
				SNew(STextBlock)
				.Text(FText::Format(LOCTEXT("Affected_ToolTip_Modified", "{0} Modified"), NumModified.Get()))
			];
		}

		if (NumAdded.Get() > 0)
		{
			ContentsWidget->AddSlot()
			.AutoWidth()
			.Padding(4.f, 4.f, 0.f, 4.f)
			[
				SNew(SImage)
				.Image(FRevisionControlStyleManager::Get().GetBrush("RevisionControl.BranchHistory.ToolTip.Added"))
			];
			ContentsWidget->AddSlot()
			.AutoWidth()
			.Padding(4.f, 4.f, 8.f, 4.f)
			[
				SNew(STextBlock)
				.Text(FText::Format(LOCTEXT("Affected_ToolTip_Added", "{0} Added"), NumAdded.Get()))
			];
		}

		if (NumRemoved.Get() > 0)
		{
			ContentsWidget->AddSlot()
			.AutoWidth()
			.Padding(4.f, 4.f, 0.f, 4.f)
			[
				SNew(SImage)
				.Image(FRevisionControlStyleManager::Get().GetBrush("RevisionControl.BranchHistory.ToolTip.Removed"))
			];
			ContentsWidget->AddSlot()
			.AutoWidth()
			.Padding(4.f, 4.f, 8.f, 4.f)
			[
				SNew(STextBlock)
				.Text(FText::Format(LOCTEXT("Affected_ToolTip_Removed", "{0} Deleted"), NumRemoved.Get()))
			];
		}

		TSharedRef<SVerticalBox> ToolTipWidget = SNew(SVerticalBox);

		ToolTipWidget->AddSlot()
		.AutoHeight()
		.Padding(0.f)
		[
			SNew(SBorder)
			.Padding(4.f)
			.BorderImage(FAppStyle::GetBrush("ContentBrowser.TileViewTooltip.ContentBorder"))
			[
				ContentsWidget.ToSharedRef()
			]
		];

		SetContentWidget(ToolTipWidget->AsShared());
	}

	virtual void OnClosed() override
	{
		ResetContentWidget();
	}

private:
	TAttribute<int32> NumModified = 0;
	TAttribute<int32> NumAdded = 0;
	TAttribute<int32> NumRemoved = 0;
};

/** SLoreSourceControlSnapshotAssetsListRow */

/** Construct function for this widget. */
void SLoreSourceControlSnapshotAssetsListRow::Construct(const FArguments& InArgs, const TSharedRef<STableViewBase>& InOwnerTableView)
{
	Row = InArgs._Row;
	Controller = InArgs._Controller;
	HistoryItem = InArgs._HistoryItem;
	AssetItem = InArgs._AssetItem;
	SourceControlControls = InArgs._SourceControlControls;

	// Styles.
	FocusButtonStyle = FAppStyle::Get().GetWidgetStyle<FButtonStyle>("SimpleButton");
	FocusButtonStyle.SetNormalPadding(FMargin(1.f, 1.f, 1.f, 1.f));
	FocusButtonStyle.SetPressedPadding(FMargin(1.f, 2.f, 1.f, 0.f));

	STableRow<TSharedPtr<FLoreSourceControlSnapshotAssetsData>>::Construct(
		FTableRowArgs()
		.Style(FAppStyle::Get(), "TableView.AlternatingRow")
		.Content()
		[
			SNew(SVerticalBox)
			+ SVerticalBox::Slot()
			.AutoHeight()
			.Padding(0.f)
			[
				SAssignNew(AssetRow, SHorizontalBox)
			]
		], InOwnerTableView);

	GenerateRow(InOwnerTableView->GetHeaderRow().ToSharedRef());
}

void SLoreSourceControlSnapshotAssetsListRow::GenerateRow(const TSharedRef<SHeaderRow>& InColumnHeaders)
{
	AssetRow->ClearChildren();
	const TIndirectArray<SHeaderRow::FColumn>& Columns = InColumnHeaders->GetColumns();
	const int32 NumColumns = Columns.Num();

	for (int32 ColumnIndex = 0; ColumnIndex < NumColumns; ++ColumnIndex)
	{
		const SHeaderRow::FColumn& Column = Columns[ColumnIndex];
		if (InColumnHeaders->ShouldGeneratedColumn(Column.ColumnId))
		{
			TSharedRef< SWidget > CellContents = GenerateWidgetForColumn(Column.ColumnId);
			if (CellContents != SNullWidget::NullWidget)
			{
				CellContents->SetClipping(EWidgetClipping::OnDemand);
			}

			switch (Column.SizeRule)
			{
			case EColumnSizeMode::Fill:
			{
				TAttribute<float> WidthBinding;
				WidthBinding.BindRaw(&Column, &SHeaderRow::FColumn::GetWidth);

				AssetRow->AddSlot()
				.FillWidth(WidthBinding)
				.HAlign(Column.CellHAlignment)
				.VAlign(Column.CellVAlignment)
				[
					CellContents
				];
			}
			break;

			case EColumnSizeMode::Fixed:
			{
				AssetRow->AddSlot()
				.AutoWidth()
				[
					SNew(SBox)
					.WidthOverride(Column.Width.Get())
					.HAlign(Column.CellHAlignment)
					.VAlign(Column.CellVAlignment)
					.Clipping(EWidgetClipping::OnDemand)
					.MinDesiredHeight(SLoreSourceControlBranchHistoryWidgetDefs::AssetRow_ItemHeight)
					[
						CellContents
					]
				];
			}
			break;

			case EColumnSizeMode::Manual:
			case EColumnSizeMode::FillSized:
			{
				auto GetColumnWidthAsOptionalSize = [&Column]() -> FOptionalSize
				{
					const float DesiredWidth = Column.GetWidth();
					return FOptionalSize(DesiredWidth);
				};

				TAttribute<FOptionalSize> WidthBinding;
				WidthBinding.Bind(TAttribute<FOptionalSize>::FGetter::CreateLambda(GetColumnWidthAsOptionalSize));

				AssetRow->AddSlot()
				.AutoWidth()
				[
					SNew(SBox)
					.WidthOverride(WidthBinding)
					.HAlign(Column.CellHAlignment)
					.VAlign(Column.CellVAlignment)
					.Clipping(EWidgetClipping::OnDemand)
					[
						CellContents
					]
				];
			}
			break;

			default:
				ensure(false);
				break;
			}
		}
	}
}

/** Overridden from SMultiColumnTableRow.  Generates a widget for this column of the list row. */
TSharedRef<SWidget> SLoreSourceControlSnapshotAssetsListRow::GenerateWidgetForColumn(const FName& ColumnName)
{
	TSharedPtr<SWidget> ItemContentWidget;

	if (ColumnName == SLoreSourceControlBranchHistoryWidgetDefs::ColumnID_AssetFilterLabel)
	{
		ItemContentWidget = SNullWidget::NullWidget;
	}
	else if (ColumnName == SLoreSourceControlBranchHistoryWidgetDefs::ColumnID_AssetNameLabel)
	{
		ItemContentWidget = SNew(SHorizontalBox)
		+ SHorizontalBox::Slot()
		.VAlign(VAlign_Center)
		.AutoWidth()
		[
			SNew(SBorder)
			.HAlign(HAlign_Center)
			.VAlign(VAlign_Center)
			.Padding(4.f, 8.f, 4.f, 8.f)
			.ToolTipText(FText::FromString(Controller->GetAssetType(AssetItem->AssetClass)))
			.BorderBackgroundColor(FColor::Transparent)
			[
				SNew(SClassPill)
				.ClassName(Controller->GetAssetType(AssetItem->AssetClass))
			]
		]
		+ SHorizontalBox::Slot()
		.Padding(4.f, 0.f, 0.f, 0.f)
		.VAlign(VAlign_Center)
		.FillWidth(1.f)
		[
			SNew(STextBlock)
			.Text(FText::FromString(AssetItem->AssetName))
		]
		+ SHorizontalBox::Slot()
		.Padding(4.f, 0.f, 0.f, 0.f)
		.HAlign(HAlign_Right)
		.VAlign(VAlign_Center)
		.AutoWidth()
		[
			SAssignNew(FocusButtonViewport, SButton)
			.ButtonStyle(&FocusButtonStyle)
			.ToolTipText(NSLOCTEXT("SLoreSourceControlConflictResolution", "Button_FocusViewport_ToolTip", "Focus on this actor in the Level Viewport."))
			.OnClicked(this, &SLoreSourceControlSnapshotAssetsListRow::OnClickedFocusViewport)
			.IsEnabled(this, &SLoreSourceControlSnapshotAssetsListRow::IsEnabledFocusViewport)
			.IsFocusable(false)
			.Visibility_Lambda([this]() { return IsVisibleFocusViewport() ? EVisibility::Visible : EVisibility::Hidden; })
			.ContentPadding(0.f)
			[
				SNew(SImage)
			#if WITH_EDITOR
				.Image(FAppStyle::GetBrush("Icons.FrameActor"))
			#else
				.Image(FAppStyle::GetBrush("Icons.box-perspective"))
			#endif
				.ColorAndOpacity_Lambda([this]() { return FocusButtonViewport.IsValid() && FocusButtonViewport->IsHovered() ? EStyleColor::White : EStyleColor::Foreground; })
			]
		]
		+ SHorizontalBox::Slot()
		.Padding(4.f, 0.f, 0.f, 0.f)
		.HAlign(HAlign_Right)
		.VAlign(VAlign_Center)
		.AutoWidth()
		[
			SAssignNew(FocusButtonContentBrowser, SButton)
			.ButtonStyle(&FocusButtonStyle)
			.ToolTipText(NSLOCTEXT("SLoreSourceControlConflictResolution", "Button_FocusContentBrowser_ToolTip", "Find this asset in the Content Browser."))
			.OnClicked(this, &SLoreSourceControlSnapshotAssetsListRow::OnClickedFocusContentBrowser)
			.IsEnabled(this, &SLoreSourceControlSnapshotAssetsListRow::IsEnabledFocusContentBrowser)
			.IsFocusable(false)
			.Visibility_Lambda([this]() { return IsVisibleFocusContentBrowser() ? EVisibility::Visible : EVisibility::Hidden; })
			.ContentPadding(0.f)
			[
				SNew(SImage)
			#if WITH_EDITOR
				.Image(FAppStyle::GetBrush("Icons.BrowseContent"))
			#else
				.Image(FAppStyle::GetBrush("Icons.Search"))
			#endif
				.ColorAndOpacity_Lambda([this]() { return FocusButtonContentBrowser.IsValid() && FocusButtonContentBrowser->IsHovered() ? EStyleColor::White : EStyleColor::Foreground; })
			]
		]
		+ SHorizontalBox::Slot()
		.Padding(4.f, 0.f, 0.f, 0.f)
		.HAlign(HAlign_Right)
		.VAlign(VAlign_Center)
		.AutoWidth()
		[
			SAssignNew(FocusButtonReferenceViewer, SButton)
			.ButtonStyle(&FocusButtonStyle)
			.ToolTipText(NSLOCTEXT("SLoreSourceControlConflictResolution", "Button_FocusReferenceViewer_ToolTip", "See what other content uses or refers to this asset."))
			.OnClicked(this, &SLoreSourceControlSnapshotAssetsListRow::OnClickedFocusReferenceViewer)
			.IsEnabled(this, &SLoreSourceControlSnapshotAssetsListRow::IsEnabledFocusReferenceViewer)
			.IsFocusable(false)
			.Visibility_Lambda([this]() { return IsVisibleFocusReferenceViewer() ? EVisibility::Visible : EVisibility::Hidden; })
			.ContentPadding(0.f)
			[
				SNew(SImage)
				.Image(FAppStyle::GetBrush("Icons.Link"))
				.ColorAndOpacity_Lambda([this]() { return FocusButtonReferenceViewer.IsValid() && FocusButtonReferenceViewer->IsHovered() ? EStyleColor::White : EStyleColor::Foreground; })
			]
		];
	}
	else if (ColumnName == SLoreSourceControlBranchHistoryWidgetDefs::ColumnID_AssetStateLabel)
	{
		ItemContentWidget = SNew(SHorizontalBox)
		+ SHorizontalBox::Slot()
		.VAlign(VAlign_Center)
		.HAlign(HAlign_Center)
		.FillWidth(1.f)
		[
			SNew(SImage)
			.Image(this, &SLoreSourceControlSnapshotAssetsListRow::GetAssetStateIconForItem)
			.ToolTipText(this, &SLoreSourceControlSnapshotAssetsListRow::GetToolTipTextForState)
		];
	}

	return ItemContentWidget.ToSharedRef();
}

/** Retrieves the appropriate icon to represent the asset state in the right column */
const FSlateBrush* SLoreSourceControlSnapshotAssetsListRow::GetAssetStateIconForItem() const
{
	static const FSlateBrush EmptyBrush = FSlateNoResource();

	switch (AssetItem->State)
	{
	case EAssetState::Added:
		return FRevisionControlStyleManager::Get().GetBrush("RevisionControl.BranchHistory.Added");
	case EAssetState::Modified:
		return FRevisionControlStyleManager::Get().GetBrush("RevisionControl.BranchHistory.Modified");
	case EAssetState::Removed:
		return FRevisionControlStyleManager::Get().GetBrush("RevisionControl.BranchHistory.Removed");
	}

	return &EmptyBrush;
}

FText SLoreSourceControlSnapshotAssetsListRow::GetToolTipTextForState() const
{
	switch (AssetItem->State)
	{
	case EAssetState::Added:
		return LOCTEXT("Asset_Added", "Added");
	case EAssetState::Modified:
		return LOCTEXT("Asset_Modified", "Modified");
	case EAssetState::Removed:
		return LOCTEXT("Asset_Removed", "Removed");
	}

	return LOCTEXT("Asset_Unknown", "?");
}

int32 SLoreSourceControlSnapshotAssetsListRow::GetNumConflictsRemaining() const
{
	return Controller->GetNumConflictsRemaining();
}

bool SLoreSourceControlSnapshotAssetsListRow::IsEnabledFocusViewport() const
{
	if (auto PinnedRow = Row.Pin())
	{
		if (PinnedRow->IsItemCompatible() && PinnedRow->IsItemOnLocalBranch())
		{
			if (HistoryItem->Id == Controller->GetLocalSnapshotId())
			{
				return Controller->IsFocusableInViewport(AssetItem->AbsoluteFilePath);
			}
			else
			{
				if (Controller->IsFocusableInViewport(AssetItem->AbsoluteFilePath))
				{
					return true;
				}
				else if (AssetItem->State != EAssetState::Removed)
				{
					return FPackageName::IsPackageFilename(AssetItem->AbsoluteFilePath);
				}
			}
		}
	}
	return false;
}

bool SLoreSourceControlSnapshotAssetsListRow::IsEnabledFocusContentBrowser() const
{
	if (auto PinnedRow = Row.Pin())
	{
		if (PinnedRow->IsItemCompatible() && PinnedRow->IsItemOnLocalBranch())
		{
			if (HistoryItem->Id == Controller->GetLocalSnapshotId())
			{
				return Controller->IsFocusableInContentBrowser(AssetItem->AbsoluteFilePath);
			}
			else
			{
				if (Controller->IsFocusableInContentBrowser(AssetItem->AbsoluteFilePath))
				{
					return true;
				}
				else if (AssetItem->State != EAssetState::Removed)
				{
					return FPackageName::IsPackageFilename(AssetItem->AbsoluteFilePath);
				}
			}
		}
	}
	return false;
}

bool SLoreSourceControlSnapshotAssetsListRow::IsEnabledFocusReferenceViewer() const
{
	if (auto PinnedRow = Row.Pin())
	{
		if (PinnedRow->IsItemCompatible() && PinnedRow->IsItemOnLocalBranch())
		{
			if (HistoryItem->Id == Controller->GetLocalSnapshotId())
			{
				return Controller->IsFocusableInReferenceViewer(AssetItem->AbsoluteFilePath);
			}
			else
			{
				if (Controller->IsFocusableInReferenceViewer(AssetItem->AbsoluteFilePath))
				{
					return true;
				}
				else if (AssetItem->State != EAssetState::Removed)
				{
					return FPackageName::IsPackageFilename(AssetItem->AbsoluteFilePath);
				}
			}
		}
	}
	return false;
}

bool SLoreSourceControlSnapshotAssetsListRow::IsVisibleFocusViewport() const
{
	return !IsPreviewMode() && IsInLocalBranch() && (bHovered || FocusContextMenu.IsValid());
}

bool SLoreSourceControlSnapshotAssetsListRow::IsVisibleFocusContentBrowser() const
{
	return !IsPreviewMode() && IsInLocalBranch() && (bHovered || FocusContextMenu.IsValid());
}

bool SLoreSourceControlSnapshotAssetsListRow::IsVisibleFocusReferenceViewer() const
{
	return !IsPreviewMode() && IsInLocalBranch() && (bHovered || FocusContextMenu.IsValid());
}

bool SLoreSourceControlSnapshotAssetsListRow::IsPreviewMode() const
{
	const TSharedPtr<SLoreSourceControlBranchHistoryListRow> PinnedRow = Row.Pin();
	return PinnedRow.IsValid() && PinnedRow->IsPreviewMode();
}

FReply SLoreSourceControlSnapshotAssetsListRow::OnClickedFocusViewport()
{
	if (HistoryItem->Id == Controller->GetLocalSnapshotId())
	{
		Controller->FocusViewport(AssetItem->AbsoluteFilePath);
	}
	else
	{
		OnShowContextMenu(
			FExecuteAction::CreateSPLambda(this,
				[Widget = StaticCastWeakPtr<SLoreSourceControlSnapshotAssetsListRow>(AsWeak())]()
				{
					if (auto PinnedWidget = Widget.Pin())
					{
						PinnedWidget->Controller->SyncTo(PinnedWidget->HistoryItem->Id);
						PinnedWidget->Controller->FocusViewport(PinnedWidget->AssetItem->AbsoluteFilePath);
					}
				}
			),
			FCanExecuteAction::CreateSPLambda(this,
				[this, Widget = StaticCastWeakPtr<SLoreSourceControlSnapshotAssetsListRow>(AsWeak())]()
				{
					if (GetNumConflictsRemaining() > 0)
					{
						return false;
					}
					if (auto PinnedWidget = Widget.Pin())
					{
						if (PinnedWidget->AssetItem->State == EAssetState::Removed)
						{
							return false;
						}
					}
					return true;
				}
			),
			FExecuteAction::CreateSPLambda(this,
				[Widget = StaticCastWeakPtr<SLoreSourceControlSnapshotAssetsListRow>(AsWeak())]()
				{
					if (auto PinnedWidget = Widget.Pin())
					{
						PinnedWidget->Controller->FocusViewport(PinnedWidget->AssetItem->AbsoluteFilePath);
					}
				}
			),
			FCanExecuteAction::CreateSPLambda(this,
				[Widget = StaticCastWeakPtr<SLoreSourceControlSnapshotAssetsListRow>(AsWeak())]()
				{
					if (auto PinnedWidget = Widget.Pin())
					{
						return PinnedWidget->Controller->IsFocusableInViewport(PinnedWidget->AssetItem->AbsoluteFilePath);
					}
					return false;
				}
			)
		);
	}
	return FReply::Handled();
}

FReply SLoreSourceControlSnapshotAssetsListRow::OnClickedFocusContentBrowser()
{
	if (HistoryItem->Id == Controller->GetLocalSnapshotId())
	{
		Controller->FocusContentBrowser(AssetItem->AbsoluteFilePath);
	}
	else
	{
		OnShowContextMenu(
			FExecuteAction::CreateSPLambda(this,
				[Widget = StaticCastWeakPtr<SLoreSourceControlSnapshotAssetsListRow>(AsWeak())]()
				{
					if (auto PinnedWidget = Widget.Pin())
					{
						PinnedWidget->Controller->SyncTo(PinnedWidget->HistoryItem->Id);
						PinnedWidget->Controller->FocusContentBrowser(PinnedWidget->AssetItem->AbsoluteFilePath);
					}
				}
			),
			FCanExecuteAction::CreateSPLambda(this,
				[this, Widget = StaticCastWeakPtr<SLoreSourceControlSnapshotAssetsListRow>(AsWeak())]()
				{
					if (GetNumConflictsRemaining() > 0)
					{
						return false;
					}
					if (auto PinnedWidget = Widget.Pin())
					{
						if (PinnedWidget->AssetItem->State == EAssetState::Removed)
						{
							return false;
						}
					}
					return true;
				}
			),
			FExecuteAction::CreateSPLambda(this,
				[Widget = StaticCastWeakPtr<SLoreSourceControlSnapshotAssetsListRow>(AsWeak())]()
				{
					if (auto PinnedWidget = Widget.Pin())
					{
						PinnedWidget->Controller->FocusContentBrowser(PinnedWidget->AssetItem->AbsoluteFilePath);
					}
				}
			),
			FCanExecuteAction::CreateSPLambda(this,
				[Widget = StaticCastWeakPtr<SLoreSourceControlSnapshotAssetsListRow>(AsWeak())]()
				{
					if (auto PinnedWidget = Widget.Pin())
					{
						return PinnedWidget->Controller->IsFocusableInContentBrowser(PinnedWidget->AssetItem->AbsoluteFilePath);
					}
					return false;
				}
			)
		);
	}
	return FReply::Handled();
}

FReply SLoreSourceControlSnapshotAssetsListRow::OnClickedFocusReferenceViewer()
{
	if (HistoryItem->Id == Controller->GetLocalSnapshotId())
	{
		Controller->FocusReferenceViewer(AssetItem->AbsoluteFilePath);
	}
	else
	{
		OnShowContextMenu(
			FExecuteAction::CreateSPLambda(this,
				[Widget = StaticCastWeakPtr<SLoreSourceControlSnapshotAssetsListRow>(AsWeak())]()
				{
					if (auto PinnedWidget = Widget.Pin())
					{
						PinnedWidget->Controller->SyncTo(PinnedWidget->HistoryItem->Id);
						PinnedWidget->Controller->FocusReferenceViewer(PinnedWidget->AssetItem->AbsoluteFilePath);
					}
				}
			),
			FCanExecuteAction::CreateSPLambda(this,
				[this, Widget = StaticCastWeakPtr<SLoreSourceControlSnapshotAssetsListRow>(AsWeak())]()
				{
					if (GetNumConflictsRemaining() > 0)
					{
						return false;
					}
					if (auto PinnedWidget = Widget.Pin())
					{
						if (PinnedWidget->AssetItem->State == EAssetState::Removed)
						{
							return false;
						}
					}
					return true;
				}
			),
			FExecuteAction::CreateSPLambda(this,
				[Widget = StaticCastWeakPtr<SLoreSourceControlSnapshotAssetsListRow>(AsWeak())]()
				{
					if (auto PinnedWidget = Widget.Pin())
					{
						PinnedWidget->Controller->FocusReferenceViewer(PinnedWidget->AssetItem->AbsoluteFilePath);
					}
				}
			),
			FCanExecuteAction::CreateSPLambda(this,
				[Widget = StaticCastWeakPtr<SLoreSourceControlSnapshotAssetsListRow>(AsWeak())]()
				{
					if (auto PinnedWidget = Widget.Pin())
					{
						return PinnedWidget->Controller->IsFocusableInReferenceViewer(PinnedWidget->AssetItem->AbsoluteFilePath);
					}
					return false;
				}
			)
		);
	}
	return FReply::Handled();
}

void SLoreSourceControlSnapshotAssetsListRow::OnShowContextMenu(FExecuteAction SyncExecute, FCanExecuteAction SyncCanExecute, FExecuteAction ViewExecute, FCanExecuteAction ViewCanExecute)
{
	FMenuBuilder MenuBuilder(/*bInShouldCloseWindowAfterMenuSelection=*/true, nullptr);

	MenuBuilder.BeginSection(NAME_None);
	{
		MenuBuilder.AddMenuEntry(FText::Format(LOCTEXT("Button_Sync", "Sync to Revision {0}"), HistoryItem->Sequence),
			LOCTEXT("Button_Sync_ToolTip", "View the version of the asset that exists in the revision you selected."),
			FSlateIcon(FAppStyle::GetAppStyleSetName(), "Icons.ArrowDown"),
			FUIAction(SyncExecute, SyncCanExecute)
		);

		MenuBuilder.AddMenuEntry(LOCTEXT("Button_View", "View in current Revision"),
			LOCTEXT("Button_View_ToolTip", "View the version of the asset that exists in your current revision."),
			FSlateIcon(FAppStyle::GetAppStyleSetName(), "Icons.ArrowRight"),
			FUIAction(ViewExecute, ViewCanExecute)
		);
	}
	MenuBuilder.EndSection();

	if (TSharedPtr<SWidget> Widget = FSlateApplication::Get().GetUserFocusedWidget(0))
	{
		FocusContextMenu = FSlateApplication::Get().PushMenu(
			Widget.ToSharedRef(),
			FWidgetPath(),
			MenuBuilder.MakeWidget(),
			FSlateApplication::Get().GetCursorPos(),
			FPopupTransitionEffect(FPopupTransitionEffect::ContextMenu)
		);
		FocusContextMenu->GetOnMenuDismissed().AddLambda(
			[this, WeakThis = AsWeak()](TSharedRef<IMenu> InMenu)
			{
				if (WeakThis.IsValid())
				{
					FocusContextMenu.Reset();
				}			}
		);
	}

}

void SLoreSourceControlSnapshotAssetsListRow::OnMouseEnter(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent)
{
	STableRow<TSharedPtr<FLoreSourceControlSnapshotAssetsData>>::OnMouseEnter(MyGeometry, MouseEvent);

	bHovered = true;

	if (auto PinnedRow = Row.Pin())
	{
		PinnedRow->SetItemHovered(AssetItem);
	}
}

void SLoreSourceControlSnapshotAssetsListRow::OnMouseLeave(const FPointerEvent& MouseEvent)
{
	bHovered = false;

	if (auto PinnedRow = Row.Pin())
	{
		PinnedRow->SetItemHovered(nullptr);
	}

	STableRow<TSharedPtr<FLoreSourceControlSnapshotAssetsData>>::OnMouseLeave(MouseEvent);
}

bool SLoreSourceControlSnapshotAssetsListRow::IsInLocalBranch() const
{
	return Controller->GetInspectingBranchName() == Controller->GetLocalBranchName();
}

/** SLoreSourceControlBranchHistoryListRow */

const FName SourceControlBranchHistoryContextMenu = TEXT("RevisionControl.BranchHistory.ContextMenu");

static void RegisterBranchHistoryContextMenu()
{
	if (!UToolMenus::Get()->IsMenuRegistered(SourceControlBranchHistoryContextMenu))
	{
		UToolMenu* ContextMenu = UToolMenus::Get()->RegisterMenu(SourceControlBranchHistoryContextMenu);
		ContextMenu->bShouldCloseWindowAfterMenuSelection = true;

		FToolMenuSection& Section = ContextMenu->FindOrAddSection("GetHistory");
		Section.AddDynamicEntry("GetHistory", FNewToolMenuSectionDelegate::CreateLambda(
			[](FToolMenuSection& InSection)
			{
				if (USourceControlBranchHistoryWidgetContext* Context = InSection.FindContext<USourceControlBranchHistoryWidgetContext>())
				{
					InSection.AddMenuEntry("GetHistory",
						LOCTEXT("GetHistory", "History"),
						LOCTEXT("GetHistoryTooltip", "Displays the history of the file in revision control."),
						FSlateIcon(FRevisionControlStyleManager::GetStyleSetName(), "RevisionControl.Actions.History"),
						FUIAction(
							FExecuteAction::CreateLambda(
								[Context]()
								{
									if (TSharedPtr<ILoreSourceControlBranchHistoryController> Controller = Context->Controller.Pin())
									{
										Controller->FocusHistoryViewer(Context->Item.FileName);
									}
								}
							),
							FCanExecuteAction::CreateLambda(
								[Context]()
								{
									if (TSharedPtr<ILoreSourceControlBranchHistoryController> Controller = Context->Controller.Pin())
									{
										return Controller->IsFocusableInHistoryViewer(Context->Item.FileName);
									}
									return false;
								}
							)
						)
					);
				}
			})
		);

		FToolMenuSection& DiffSection = ContextMenu->FindOrAddSection("Diff");
		DiffSection.AddDynamicEntry("Diff", FNewToolMenuSectionDelegate::CreateLambda(
			[](FToolMenuSection& InSection)
			{
				if (USourceControlBranchHistoryWidgetContext* Context = InSection.FindContext<USourceControlBranchHistoryWidgetContext>())
				{
					InSection.AddMenuEntry("DiffAgainstPreviousRevision",
						LOCTEXT("DiffAgainstPreviousRevision", "Diff Against Previous Revision"),
						LOCTEXT("DiffAgainstPreviousRevisionTooltip", "Shows what this revision changed in the file."),
						FSlateIcon(FRevisionControlStyleManager::GetStyleSetName(), "RevisionControl.Actions.Diff"),
						FUIAction(
							FExecuteAction::CreateLambda(
								[Context]()
								{
									if (TSharedPtr<ILoreSourceControlBranchHistoryController> Controller = Context->Controller.Pin())
									{
										Controller->DiffAgainstPreviousRevision(Context->Item.FileName, Context->Item.RevisionId);
									}
								}
							),
							FCanExecuteAction::CreateLambda(
								[Context]()
								{
									if (TSharedPtr<ILoreSourceControlBranchHistoryController> Controller = Context->Controller.Pin())
									{
										return Controller->IsDiffableAgainstPreviousRevision(Context->Item.FileName, Context->Item.RevisionId);
									}
									return false;
								}
							)
						)
					);

					InSection.AddMenuEntry("DiffAgainstWorkspace",
						LOCTEXT("DiffAgainstWorkspace", "Diff Against Workspace"),
						LOCTEXT("DiffAgainstWorkspaceTooltip", "Shows how the file at this revision differs from the copy in the workspace."),
						FSlateIcon(FRevisionControlStyleManager::GetStyleSetName(), "RevisionControl.Actions.Diff"),
						FUIAction(
							FExecuteAction::CreateLambda(
								[Context]()
								{
									if (TSharedPtr<ILoreSourceControlBranchHistoryController> Controller = Context->Controller.Pin())
									{
										Controller->DiffAgainstWorkspace(Context->Item.FileName, Context->Item.RevisionId);
									}
								}
							),
							FCanExecuteAction::CreateLambda(
								[Context]()
								{
									if (TSharedPtr<ILoreSourceControlBranchHistoryController> Controller = Context->Controller.Pin())
									{
										return Controller->IsDiffableAgainstWorkspace(Context->Item.FileName, Context->Item.RevisionId);
									}
									return false;
								}
							)
						)
					);
				}
			})
		);
	}
}

/** Construct function for this widget. */
void SLoreSourceControlBranchHistoryListRow::Construct(const FArguments& InArgs, const TSharedRef<STableViewBase>& InOwnerTableView)
{
	bPendingRefresh = false;

	Controller = InArgs._Controller;
	Item = InArgs._Item;
	SourceControlControls = InArgs._SourceControlControls;
	bPreviewMode = InArgs._PreviewMode;

	// Resolved now rather than on demand: the panel can start inspecting another repository while this row
	// is still on screen, and the row must keep answering for the one its revision actually came from.
	RepositoryRoot = InArgs._RepositoryRootOverride.IsEmpty() ? InArgs._Controller->GetInspectingRepositoryRoot() : InArgs._RepositoryRootOverride;

	RegisterBranchHistoryContextMenu();

	UnexpandedRowStyle = FTableRowStyle(FAppStyle::Get().GetWidgetStyle<FTableRowStyle>("TableView.Row"));

	ExpandedRowStyle = FTableRowStyle(FAppStyle::Get().GetWidgetStyle<FTableRowStyle>("TableView.Row"));
	ExpandedRowStyle.SetEvenRowBackgroundHoveredBrush(ExpandedRowStyle.EvenRowBackgroundBrush);
	ExpandedRowStyle.SetOddRowBackgroundHoveredBrush(ExpandedRowStyle.OddRowBackgroundBrush);

	SnapshotAssetsListMapChangedDelegate = Controller->RegisterSourceControlSnapshotAssetsListMapChanged(
		FLoreSourceControlSnapshotAssetsListMapChanged::FDelegate::CreateSP(this, &SLoreSourceControlBranchHistoryListRow::OnSourceControlSnapshotAssetsListMapChanged)
	);

	STableRow<TSharedPtr<FLoreSourceControlBranchHistoryData>>::Construct(
		FTableRowArgs()
		.Content()
		[
			SNew(SVerticalBox)
			+ SVerticalBox::Slot() // Sparse Row
			.AutoHeight()
			.Padding(0.f)
			[
				SAssignNew(SnapshotRow, SHorizontalBox)
			]
		], InOwnerTableView);

	GenerateRow(InOwnerTableView->GetHeaderRow().ToSharedRef());
}

SLoreSourceControlBranchHistoryListRow::~SLoreSourceControlBranchHistoryListRow()
{
	if (!IsEngineExitRequested())
	{
		Controller->UnregisterSourceControlSnapshotAssetsListMapChanged(SnapshotAssetsListMapChangedDelegate);
		SnapshotAssetsListMapChangedDelegate.Reset();
	}
}

void SLoreSourceControlBranchHistoryListRow::GenerateRow(const TSharedRef<SHeaderRow>& InColumnHeaders)
{
	SnapshotRow->ClearChildren();
	const TIndirectArray<SHeaderRow::FColumn>& Columns = InColumnHeaders->GetColumns();
	const int32 NumColumns = Columns.Num();

	for (int32 ColumnIndex = 0; ColumnIndex < NumColumns; ++ColumnIndex)
	{
		const SHeaderRow::FColumn& Column = Columns[ColumnIndex];
		if (InColumnHeaders->ShouldGeneratedColumn(Column.ColumnId))
		{
			TSharedRef<SWidget> CellContents = GenerateWidgetForColumn(Column.ColumnId);
			if (CellContents != SNullWidget::NullWidget)
			{
				CellContents->SetClipping(EWidgetClipping::OnDemand);
			}

			switch (Column.SizeRule)
			{
			case EColumnSizeMode::Fill:
			{
				TAttribute<float> WidthBinding;
				WidthBinding.BindRaw(&Column, &SHeaderRow::FColumn::GetWidth);

				SnapshotRow->AddSlot()
				.FillWidth(WidthBinding)
				.HAlign(Column.CellHAlignment)
				.VAlign(Column.CellVAlignment)
				[
					CellContents
				];
			}
			break;

			case EColumnSizeMode::Fixed:
			{
				SnapshotRow->AddSlot()
				.AutoWidth()
				[
					SNew(SBox)
					.WidthOverride(Column.Width.Get())
					.HAlign(Column.CellHAlignment)
					.VAlign(Column.CellVAlignment)
					.Clipping(EWidgetClipping::OnDemand)
					.MinDesiredHeight_Lambda([this]()
					{
						return bExpanded ? 0 : SLoreSourceControlBranchHistoryWidgetDefs::SnapshotRow_ItemHeight;
					})
					[
						CellContents
					]
				];
			}
			break;

			case EColumnSizeMode::Manual:
			case EColumnSizeMode::FillSized:
			{
				auto GetColumnWidthAsOptionalSize = [&Column]() -> FOptionalSize
				{
					const float DesiredWidth = Column.GetWidth();
					return FOptionalSize(DesiredWidth);
				};

				TAttribute<FOptionalSize> WidthBinding;
				WidthBinding.Bind(TAttribute<FOptionalSize>::FGetter::CreateLambda(GetColumnWidthAsOptionalSize));

				SnapshotRow->AddSlot()
				.AutoWidth()
				[
					SNew(SBox)
					.WidthOverride(WidthBinding)
					.HAlign(Column.CellHAlignment)
					.VAlign(Column.CellVAlignment)
					.Clipping(EWidgetClipping::OnDemand)
					[
						CellContents
					]
				];
			}
			break;

			default:
				ensure(false);
				break;
			}
		}
	}
}

FReply SLoreSourceControlBranchHistoryListRow::OnMouseButtonDown(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent)
{
	// The ListView is configured as SelectionMode::Single so the row color changes when hovered.
	// However, we don't actually want anything to be selected so ignore mouse clicks.

	return FReply::Handled();
}

/** Retrieves the appropriate icon to represent the revision state in the leftmost column */
EBranchHistoryStateIcon SLoreSourceControlBranchHistoryListRow::GetStateIconType() const
{
	auto ComputeStateIconType = [this]()
		{
			if (!Item.IsValid())
			{
				return EBranchHistoryStateIcon::None;
			}
			
			// Every icon below places the revision relative to the local one, which a preview cannot establish.
			if (bPreviewMode)
			{
				return EBranchHistoryStateIcon::None;
			}

			// Identity is the only durable test for the local snapshot, as the rewound flag resets on editor restart.
			// A branch we are merely inspecting keeps its branch glyph even when we happen to be synced to its point.
			const bool bIsLocalSnapshot = IsInspectingLocalBranch() && Item->Id == Controller->GetLocalSnapshotId();
			if (IsItemBranchPoint() && !bIsLocalSnapshot)
			{
				return EBranchHistoryStateIcon::BranchPoint;
			}

			// Restricted to the local branch for the same reason: a revision we are synced to can also appear
			// in another branch's history, where the check glyph would place us on a branch we are not on.
			if (bIsLocalSnapshot)
			{
				const bool bHasChangesToCheckIn = SourceControlControls->HasSourceControlChangesToCheckIn();

				if (GetNumConflictsRemaining() > 0)
				{
					return EBranchHistoryStateIcon::Conflicted;
				}
				else if (bHasChangesToCheckIn)
				{
					// When rewound we intentionally keep showing the Rewound glyph until checking in
					// changes while rewound is re-enabled (see RevisionControl.CheckInAvailableRewound).
					return IsItemRewound() ? EBranchHistoryStateIcon::Rewound : EBranchHistoryStateIcon::CheckInAvailable;
				}
				else
				{
					return IsItemRewound() ? EBranchHistoryStateIcon::Rewound : EBranchHistoryStateIcon::CheckCircle;
				}
			}

			if (Item->BranchId != Controller->GetLocalBranchId() && Item->Id == Controller->GetBranchRemoteHead(Item->BranchId))
			{
				return EBranchHistoryStateIcon::RemoteHead;
			}

			if (Item->BranchId == Controller->GetLocalBranchId() && Item->Sequence > Controller->GetLocalSnapshotSequence(RepositoryRoot))
			{
				return EBranchHistoryStateIcon::None;
			}

			if (Item->bIsSkipped)
			{
				return EBranchHistoryStateIcon::Skipped;
			}

			if (Controller->IsBoundarySnapshot(Item->Id))
			{
				return EBranchHistoryStateIcon::Boundary;
			}

			if (Item->Sequence == 1)
			{
				return EBranchHistoryStateIcon::SequenceStart;
			}

			return EBranchHistoryStateIcon::VerticalLine;
		};

	if (CachedStateIconFrame != GFrameCounter)
	{
		CachedStateIcon = ComputeStateIconType();
		CachedStateIconFrame = GFrameCounter;
	}

	return CachedStateIcon;
}

bool SLoreSourceControlBranchHistoryListRow::HasOlderRevisionBelow() const
{
	if (!Item.IsValid())
	{
		return false;
	}

	// Matches the controller's bAtInitialRevision test so the two cannot disagree on where history ends.
	return !IsItemBranchPoint() && Item->Sequence != 1;
}

bool SLoreSourceControlBranchHistoryListRow::HasNewerRevisionAbove() const
{
	// Rows run newest first, and a row above a branch point is never blanked, so position alone is safe.
	return IndexInList > 0;
}

const FSlateColor SLoreSourceControlBranchHistoryListRow::GetBranchColor() const
{
	const FString& Identifier = Controller->GetInspectingBranchId();
	// Copied from SAvatar
	// Warning: changing the hash computation could create discrepancies with other Epic owned systems' avatar
	// appearance.
	uint32 HashValue = 5381;
	using FStringUtf8 = TStringConversion<TStringConvert<FString::ElementType, UTF8CHAR>>;
	const FStringUtf8 IdentifierUtf8 = StringCast<UTF8CHAR>(*Identifier);
	const FUtf8StringView IdentifierUtf8View(IdentifierUtf8.Get(), IdentifierUtf8.Length());
	for (const UTF8CHAR Byte : IdentifierUtf8View)
	{
		HashValue = ((HashValue << 5) + HashValue) + Byte;
	}
	const uint8 H = ((HashValue >> 0) & 0xFF) ^ ((HashValue >> 8) & 0xFF) ^ ((HashValue >> 16) & 0xFF) ^ ((HashValue >> 24) & 0xFF);
	const uint8 S = 128 + ((HashValue >> 8) & 0x7F);
	const uint8 V = 128 + ((HashValue >> 16) & 0x7F) / 2;
	return FLinearColor::FromSRGBColor(FLinearColor::MakeFromHSV8(H, S, V).QuantizeRound());
}

/** Retrieves the appropriate icon to represent the sync action associated with the revision */
const FSlateBrush* SLoreSourceControlBranchHistoryListRow::GetSyncIconForItem() const
{
	return FRevisionControlStyleManager::Get().GetBrush("RevisionControl.StatusBar.NotAtLatestRevision");
}

/** Retrieves the appropriate icon to represent the restore action associated with the snapshot */
const FSlateBrush* SLoreSourceControlBranchHistoryListRow::GetRestoreIconForItem() const
{
	return FRevisionControlStyleManager::Get().GetBrush("RevisionControl.StatusBar.Promote");
}

/** Retrieves the appropriate icon for the copy action associated with the snapshot */
const FSlateBrush* SLoreSourceControlBranchHistoryListRow::GetCopyIconForItem() const
{
	return FAppStyle::Get().GetBrush("GenericCommands.Copy");
}

/** Retrieves the appropriate tooltip text for the sync / rewind action associated with the revision */
FText SLoreSourceControlBranchHistoryListRow::GetSyncToolTipForItem() const
{
	return FText::Format(LOCTEXT("ToolTip_Sync", "Sync your local copy of the project to revision {0}."), Item->Sequence);
}

/** Retrieves the appropriate tooltip text for the restore action associated with the revision */
FText SLoreSourceControlBranchHistoryListRow::GetRestoreToolTipForItem() const
{
	return LOCTEXT("ToolTip_Restore", "Restore this copy of the project as the latest revision.");
}

/** Retrieves the appropriate tooltip text for the copy action associated with the revision */
FText SLoreSourceControlBranchHistoryListRow::GetCopyToolTipForItem() const
{
	return LOCTEXT("ToolTip_Copy", "Copy revision description.");
}

/** Retrieves the appropriate tooltip text for the display name associated with the revision */
FText SLoreSourceControlBranchHistoryListRow::GetNameToolTipForItem() const
{
	if (!IsItemCompatible())
	{
		return LOCTEXT("NotCompatible", "Your editor version is not compatible with this revision.");
	}

	if (!bPreviewMode && !IsItemOnLocalBranch())
	{
		return LOCTEXT("NotOnBranch", "Your active branch is different from the branch on which this revision was created.");
	}

	return FText::Format(LOCTEXT("UserId", "Id: {0}"), FText::FromString(Item->CreatedBy.Id));
}

/** Retrieves the appropriate tooltip text for the message associated with the revision */
FText SLoreSourceControlBranchHistoryListRow::GetMessageToolTipForItem() const
{
	if (!IsItemCompatible())
	{
		return LOCTEXT("NotCompatible", "Your editor version is not compatible with this revision.");
	}

	// The branch point displays a synthesized "branched from" line rather than a real revision message;
	// surface that same text so the tooltip matches the (potentially elided) row instead of the off-branch warning.
	if (IsItemBranchPoint())
	{
		return GetMessageForItem();
	}

	if (!bPreviewMode && !IsItemOnLocalBranch())
	{
		return LOCTEXT("NotOnBranch", "Your active branch is different from the branch on which this revision was created.");
	}

	return FText::FromString(Item->Message);
}

FText SLoreSourceControlBranchHistoryListRow::GetMessageForItem() const
{
	if (IsItemBranchPoint())
	{
		const FString& ParentBranchId = Controller->GetParentBranchId(Controller->GetInspectingBranchId());
		const FString& BranchName = Controller->GetBranchName(ParentBranchId);

		return FText::Format(
			LOCTEXT("BranchPointMessage", "{0} branched from '{1}' revision {2}"),
			{ FText::FromString(GetCreatorNameForItem()), FText::FromString(BranchName), Item->Sequence }
		);
	}

	FString Message = Item->Message;
	Message.ReplaceInline(TEXT("\r\n"), TEXT(" "));
	Message.ReplaceInline(TEXT("\n"), TEXT(" "));

	return FText::FromString(Message);
}

FString SLoreSourceControlBranchHistoryListRow::GetCreatorNameForItem() const
{
	// The branch point revision belongs to the parent branch, so its author is not the branch creator
	if (IsItemBranchPoint())
	{
		return Controller->GetBranchCreatorName(Controller->GetInspectingBranchId());
	}
	return Item->CreatedBy.DisplayName;
}

FString SLoreSourceControlBranchHistoryListRow::GetCreatorIdForItem() const
{
	if (IsItemBranchPoint())
	{
		return Controller->GetBranchCreatorId(Controller->GetInspectingBranchId());
	}
	return Item->CreatedBy.Id;
}

/** Overridden from SMultiColumnTableRow.  Generates a widget for this column of the list row. */
TSharedRef<SWidget> SLoreSourceControlBranchHistoryListRow::GenerateWidgetForColumn(const FName& ColumnName)
{
	TSharedPtr<SWidget> ItemContentWidget;
	if (ColumnName == SLoreSourceControlBranchHistoryWidgetDefs::ColumnID_SequenceLabel)
	{
		static FSlateRoundedBoxBrush LeftPillBrush(FStyleColors::Warning, FVector4(9.5f, 0.f, 0.f, 9.5f), FVector2D(26.f, 19.f));
		static FSlateRoundedBoxBrush RightPillBrush(FStyleColors::Warning, FVector4(0.f, 9.5f, 9.5f, 0.f), FVector2D(200.f, 19.f));
		static FSlateRoundedBoxBrush CentrePillBrush(FStyleColors::Warning, FVector4(0.f, 0.f, 0., 0.f), FVector2D(1.f, 19.f));

		ItemContentWidget = SNew(SVerticalBox)
		+ SVerticalBox::Slot()
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot()					// Revision State Icon
			.AutoWidth()
			.Padding(2.f, 0.f, 0.f, 0.f)
			.VAlign(VAlign_Center)
			[
				SNew(SOverlay)
				+ SOverlay::Slot()
				.VAlign(VAlign_Center)
				[
					SNew(SImage)
					.Visibility(this, &SLoreSourceControlBranchHistoryListRow::GetClientRewoundPillVisibility)
					.Image(&LeftPillBrush)
				]
				+ SOverlay::Slot()					// Branch point: coloured circle + branch glyph
				.VAlign(VAlign_Center)
				[
					SNew(SOverlay)
					.Visibility_Lambda([this]() { return GetStateIconType() == EBranchHistoryStateIcon::BranchPoint ? EVisibility::Visible : EVisibility::Collapsed; })
					+ SOverlay::Slot()
					[
						SNew(SImage)
						.Visibility_Lambda([this]() { return HasNewerRevisionAbove() ? EVisibility::Visible : EVisibility::Collapsed; })
						.Image(FRevisionControlStyleManager::Get().GetBrush("RevisionControl.TailUp"))
						.ColorAndOpacity(GetBranchColor())
					]
					+ SOverlay::Slot()
					[
						SNew(SImage)
						.Image(FRevisionControlStyleManager::Get().GetBrush("RevisionControl.Circle"))
						.ColorAndOpacity(GetBranchColor())
					]
					+ SOverlay::Slot()
					[
						SNew(SImage)
						.Image(FRevisionControlStyleManager::Get().GetBrush("RevisionControl.BranchGlyph"))
					]
				]
				+ SOverlay::Slot()					// Local snapshot with unresolved conflicts
				.VAlign(VAlign_Center)
				[
					SNew(SOverlay)
					.Visibility_Lambda([this]() { return GetStateIconType() == EBranchHistoryStateIcon::Conflicted ? EVisibility::Visible : EVisibility::Collapsed; })
					+ SOverlay::Slot()
					[
						SNew(SImage)
						.Visibility_Lambda([this]() { return HasOlderRevisionBelow() ? EVisibility::Visible : EVisibility::Collapsed; })
						.Image(FRevisionControlStyleManager::Get().GetBrush("RevisionControl.TailDown"))
						.ColorAndOpacity(GetBranchColor())
					]
					+ SOverlay::Slot()
					[
						SNew(SImage)
						.Image(FRevisionControlStyleManager::Get().GetBrush("RevisionControl.ConflictedState"))
						.ColorAndOpacity(FLinearColor::FromSRGBColor(FColor::FromHex("#FFB800")))
					]
				]
				+ SOverlay::Slot()					// Local snapshot with local changes ready to check in
				.VAlign(VAlign_Center)
				[
					SNew(SOverlay)
					.Visibility_Lambda([this]() { return GetStateIconType() == EBranchHistoryStateIcon::CheckInAvailable ? EVisibility::Visible : EVisibility::Collapsed; })
					+ SOverlay::Slot()
					[
						SNew(SImage)
						.Visibility_Lambda([this]() { return HasOlderRevisionBelow() ? EVisibility::Visible : EVisibility::Collapsed; })
						.Image(FRevisionControlStyleManager::Get().GetBrush("RevisionControl.TailDown"))
						.ColorAndOpacity(GetBranchColor())
					]
					+ SOverlay::Slot()
					[
						SNew(SImage)
						.Image(FRevisionControlStyleManager::Get().GetBrush("RevisionControl.CheckInAvailable"))
						.ColorAndOpacity(FLinearColor::FromSRGBColor(FColor::FromHex("#13AFF0")))
					]
				]
				+ SOverlay::Slot()					// Local snapshot the user has rewound to
				.VAlign(VAlign_Center)
				[
					SNew(SOverlay)
					.Visibility_Lambda([this]() { return GetStateIconType() == EBranchHistoryStateIcon::Rewound ? EVisibility::Visible : EVisibility::Collapsed; })
					+ SOverlay::Slot()
					[
						SNew(SImage)
						.Visibility_Lambda([this]() { return HasOlderRevisionBelow() ? EVisibility::Visible : EVisibility::Collapsed; })
						.Image(FRevisionControlStyleManager::Get().GetBrush("RevisionControl.TailDown"))
						.ColorAndOpacity(GetBranchColor())
					]
					+ SOverlay::Slot()
					[
						SNew(SImage)
						.Image(FRevisionControlStyleManager::Get().GetBrush("RevisionControl.Rewound"))
						.ColorAndOpacity(GetBranchColor())
					]
				]
				+ SOverlay::Slot()					// Local snapshot, up to date: coloured circle + check glyph
				.VAlign(VAlign_Center)
				[
					SNew(SOverlay)
					.Visibility_Lambda([this]() { return GetStateIconType() == EBranchHistoryStateIcon::CheckCircle ? EVisibility::Visible : EVisibility::Collapsed; })
					+ SOverlay::Slot()
					[
						SNew(SImage)
						.Visibility_Lambda([this]() { return HasOlderRevisionBelow() ? EVisibility::Visible : EVisibility::Collapsed; })
						.Image(FRevisionControlStyleManager::Get().GetBrush("RevisionControl.TailDown"))
						.ColorAndOpacity(GetBranchColor())
					]
					+ SOverlay::Slot()
					[
						SNew(SImage)
						.Image(FRevisionControlStyleManager::Get().GetBrush("RevisionControl.Circle"))
						.ColorAndOpacity(GetBranchColor())
					]
					+ SOverlay::Slot()
					[
						SNew(SImage)
						.Image(FRevisionControlStyleManager::Get().GetBrush("RevisionControl.CheckGlyph"))
					]
				]
				+ SOverlay::Slot()					// Head of a remote branch
				.VAlign(VAlign_Center)
				[
					SNew(SImage)
					.Visibility_Lambda([this]() { return GetStateIconType() == EBranchHistoryStateIcon::RemoteHead ? EVisibility::Visible : EVisibility::Collapsed; })
					.Image(FRevisionControlStyleManager::Get().GetBrush("RevisionControl.VerticalLineEnd"))
					.ColorAndOpacity(GetBranchColor())
				]
				+ SOverlay::Slot()					// Skipped revision
				.VAlign(VAlign_Center)
				[
					SNew(SImage)
					.Visibility_Lambda([this]() { return GetStateIconType() == EBranchHistoryStateIcon::Skipped ? EVisibility::Visible : EVisibility::Collapsed; })
					.Image(FRevisionControlStyleManager::Get().GetBrush("RevisionControl.VerticalLineDashed"))
				]
				+ SOverlay::Slot()					// Boundary snapshot
				.VAlign(VAlign_Center)
				[
					SNew(SImage)
					.Visibility_Lambda([this]() { return GetStateIconType() == EBranchHistoryStateIcon::Boundary ? EVisibility::Visible : EVisibility::Collapsed; })
					.Image(FRevisionControlStyleManager::Get().GetBrush("RevisionControl.LineCircle"))
					.ColorAndOpacity(GetBranchColor())
				]
				+ SOverlay::Slot()					// First revision in the branch
				.VAlign(VAlign_Center)
				[
					SNew(SImage)
					.Visibility_Lambda([this]() { return GetStateIconType() == EBranchHistoryStateIcon::SequenceStart ? EVisibility::Visible : EVisibility::Collapsed; })
					.Image(FRevisionControlStyleManager::Get().GetBrush("RevisionControl.VerticalLineStart"))
					.ColorAndOpacity(GetBranchColor())
				]
				+ SOverlay::Slot()					// Ordinary in-line revision
				.VAlign(VAlign_Center)
				[
					SNew(SImage)
					.Visibility_Lambda([this]() { return GetStateIconType() == EBranchHistoryStateIcon::VerticalLine ? EVisibility::Visible : EVisibility::Collapsed; })
					.Image(FRevisionControlStyleManager::Get().GetBrush("RevisionControl.VerticalLine"))
					.ColorAndOpacity(GetBranchColor())
				]
			]
			+ SHorizontalBox::Slot()				// Expander arrow
			.AutoWidth()
			.VAlign(VAlign_Center)
			[
				SNew(SOverlay)
				+ SOverlay::Slot()
				.Padding(-4.f) // Intentional negative padding to remove faint border around background
				.VAlign(VAlign_Center)
				[
					SNew(SImage)
					.Image(&CentrePillBrush)
					.Visibility(this, &SLoreSourceControlBranchHistoryListRow::GetClientRewoundPillVisibility)
				]
				+ SOverlay::Slot()
				.VAlign(VAlign_Center)
				[
					SNew(SVerticalBox)
					+ SVerticalBox::Slot()
					.AutoHeight()
					[
						SNew(SWidgetSwitcher)
						.WidgetIndex_Lambda([this]()
						{
							return IsItemRewound() ? 1 : 0;
						})
						+ SWidgetSwitcher::Slot()
						[
							SNew(SExpanderArrow, SharedThis(this))	// Expander arrow styled for non-rewound items
							.ToolTipText(LOCTEXT("Button_Expand_ToolTip", "Expand revision information."))
							.StyleSet(&FCoreStyle::Get())
							.ShouldDrawWires(false)
						]
						+ SWidgetSwitcher::Slot()
						[
							SNew(SExpanderArrow, SharedThis(this))	// Expander arrow styled for rewound items
							.ToolTipText(LOCTEXT("Button_Expand_ToolTip", "Expand revision information."))
							.StyleSet(&FLoreSourceControlBranchHistoryExpanderStyle::Get())
							.ShouldDrawWires(false)
						]
					]
				]
			]
			+ SHorizontalBox::Slot()					// Revision Sequence
			.Padding(0.f, 2.f, 0.f, 2.f)
			.VAlign(VAlign_Center)
			[
				SNew(SOverlay)
				+ SOverlay::Slot()
				.VAlign(VAlign_Center)
				[
					SNew(SImage)
					.Image(&RightPillBrush)
					.Visibility(this, &SLoreSourceControlBranchHistoryListRow::GetClientRewoundPillVisibility)
				]
				+ SOverlay::Slot()
				.Padding(4.0f, 0.f, 0.f, 0.f)
				.VAlign(VAlign_Center)
				[
					SNew(STextBlock)
					.Text(FText::FromString(FString::Printf(TEXT("%" UINT64_FMT), Item->Sequence)))
					.ColorAndOpacity_Lambda([this]()
					{
						if (IsItemRewound())
						{
							return FStyleColors::AccentBlack;
						}
						else
						{
							return FStyleColors::Foreground;
						}
					})
				]
			]
		]
		+ SVerticalBox::Slot()
			.AutoHeight()
			[
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot()					// Line extension
				.MaxWidth(26.0f)
				.Padding(2.f, 0.f, 0.f, 0.f)
				.VAlign(VAlign_Center)
				[
					SAssignNew(AssetsListLine, SVerticalBox)
					.Visibility_Lambda([this]() { return bExpanded && !bPreviewMode ? EVisibility::Visible : EVisibility::Collapsed; })
				]
				+ SHorizontalBox::Slot()				// Filler for alignment
				.VAlign(VAlign_Center)
				[
					SNew(SSpacer)
				]
			];
	}
	else if (ColumnName == SLoreSourceControlBranchHistoryWidgetDefs::ColumnID_DetailsLabel)
	{
		ItemContentWidget = SNew(SVerticalBox)
		+ SVerticalBox::Slot()
		.AutoHeight()
		[
			SNew(SHorizontalBox)
			.Visibility_Lambda([this]() { return IsItemExpanded() ? EVisibility::Collapsed : EVisibility::Visible; })
			+ SHorizontalBox::Slot()
			[
				GenerateSparseDetailsColumn().ToSharedRef()
			]
		]
		+ SVerticalBox::Slot()
		.AutoHeight()
		[
			SNew(SHorizontalBox)
			.Visibility_Lambda([this]() { return IsItemExpanded() ? EVisibility::Visible : EVisibility::Collapsed; })
			+ SHorizontalBox::Slot()
			.Padding(0.f, 0.f, 8.f, 4.f)
			[
				GenerateExpandedDetailsColumn().ToSharedRef()
			]
		];
	}

	return ItemContentWidget.ToSharedRef();
}

TSharedPtr<SWidget> SLoreSourceControlBranchHistoryListRow::GenerateSparseDetailsColumn()
{
	const auto NormalizeUserId = [](const FString& UserId)
	{
		return UserId.Replace(TEXT("-"), TEXT(""));
	};

	const FString CreatorName = GetCreatorNameForItem();

	return SNew(SHorizontalBox)
	+ SHorizontalBox::Slot()					// Creator Avatar
	.AutoWidth()
	.VAlign(VAlign_Center)
	.Padding(12.f, 2.f, 4.f, 2.f)
	[
		SNew(SAvatar)
		.Identifier(NormalizeUserId(GetCreatorIdForItem()))
		.Description(CreatorName)
		.ToolTipText(FText::FromString(CreatorName))
	]
	+ SHorizontalBox::Slot()					// Creator Name
	.VAlign(VAlign_Center)
	.AutoWidth()
	.Padding(4.f, 2.f, 4.f, 2.f)
	[
		SNew(STextBlock)
		.Text(FText::FromString(CreatorName))
		.Font(FAppStyle::Get().GetFontStyle("NormalFontBold"))
		.ToolTipText(this, &SLoreSourceControlBranchHistoryListRow::GetNameToolTipForItem)
		.ColorAndOpacity(IsItemTextEnabled() ? EStyleColor::Foreground : EStyleColor::AccentGray)
		.Visibility(IsItemBranchPoint() ? EVisibility::Collapsed : EVisibility::Visible)
	]
	+ SHorizontalBox::Slot()					// Revision Message
	.VAlign(VAlign_Center)
	.FillWidth(1.f)
	.Padding(4.f, 2.f, 0.f, 2.f)
	[
		SNew(STextBlock)
		.Text(GetMessageForItem())
		.ToolTipText(this, &SLoreSourceControlBranchHistoryListRow::GetMessageToolTipForItem)
		.OverflowPolicy(ETextOverflowPolicy::Ellipsis)
		.ColorAndOpacity(IsItemTextEnabled() ? EStyleColor::Foreground : EStyleColor::AccentGray)
	]
	+ SHorizontalBox::Slot()					// Sync Button
	.VAlign(VAlign_Center)
	.AutoWidth()
	.Padding(4.f, 0.f, 4.f, 0.f)
	[
		SNew(SButton)
		.ContentPadding(FMargin(-7.f, 2.f)) // Intentional negative padding
		.Visibility_Lambda([this]()
		{
			if (GetNumConflictsRemaining() == 0
				&& IsHovered()
				&& Item->Id != Controller->GetLocalSnapshotId()
				&& IsItemSyncable())
			{
				return EVisibility::Visible;
			}
			return EVisibility::Hidden;
		})
		[
			SNew(SImage)
			.Image(this, &SLoreSourceControlBranchHistoryListRow::GetSyncIconForItem)
		]
		.OnClicked_Lambda([this]()
		{
			return Controller->SyncTo(Item->Id);
		})
		.ToolTipText(this, &SLoreSourceControlBranchHistoryListRow::GetSyncToolTipForItem)
	]
	+ SHorizontalBox::Slot()					// Restore Button
	.VAlign(VAlign_Center)
	.AutoWidth()
	.Padding(4.f, 0.f, 4.f, 0.f)
	[
		SNew(SButton)
		.ContentPadding(FMargin(-7.f, 2.f)) // Intentional negative padding
		.Visibility_Lambda([this]()
		{
			return GetNumConflictsRemaining() == 0 && IsItemRewound() ? EVisibility::Visible : EVisibility::Collapsed;
		})
		[
			SNew(SImage)
			.Image(this, &SLoreSourceControlBranchHistoryListRow::GetRestoreIconForItem)
		]
		.OnClicked_Lambda([this]()
		{
			return Controller->RestoreAsLatest(RepositoryRoot);
		})
		.ToolTipText(this, &SLoreSourceControlBranchHistoryListRow::GetRestoreToolTipForItem)
	]
	+ SHorizontalBox::Slot()					// Conflicts Remaining hypertext
	.VAlign(VAlign_Center)
	.AutoWidth()
	.Padding(4.f, 0.f, 8.f, 0.f)
	[
		SNew(SHyperlink)
		.Visibility_Lambda([this]()
		{
			return (!bPreviewMode && GetNumConflictsRemaining() > 0 && Item->Id == Controller->GetLocalSnapshotId()) ? EVisibility::Visible : EVisibility::Collapsed;
		})
		.Text_Lambda([this]() { return FText::Format(LOCTEXT("ConflictsRemaining", "{0} {0}|plural(one=Conflict,other=Conflicts)"), GetNumConflictsRemaining()); })
		.TextStyle(FAppStyle::Get(), "RichTextBlock.Bold")
		.UnderlineStyle(FAppStyle::Get(), "NoBorder")
		.OnNavigate_Lambda([this]()
		{
			if (IConsoleObject* CObj = IConsoleManager::Get().FindConsoleObject(TEXT("LoreSourceControl.FocusConflictResolution")))
			{
				CObj->AsCommand()->Execute(/*Args=*/TArray<FString>(), /*InWorld=*/nullptr, *GLog);
			}
		})
	];
}

TSharedPtr<SWidget> SLoreSourceControlBranchHistoryListRow::GenerateExpandedDetailsColumn()
{
	const auto NormalizeUserId = [](const FString& UserId)
	{
		return UserId.Replace(TEXT("-"), TEXT(""));
	};

	return SNew(SBorder)
		.BorderImage(FLoreSourceControlBranchHistoryStyle::Get().GetBrush("ExpandedItemBorder"))
		.Padding(8.f, 4.f, 8.f, 8.f)
		[
			SNew(SOverlay)
			+ SOverlay::Slot()
			[
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot()									// Creator Avatar
				.AutoWidth()
				.VAlign(VAlign_Top)
				.Padding(4.f, 2.f)
				[
					SNew(SAvatar)
					.Identifier(NormalizeUserId(Item->CreatedBy.Id))
					.Description(Item->CreatedBy.DisplayName)
					.ToolTipText(FText::FromString(Item->CreatedBy.DisplayName))
				]
				+ SHorizontalBox::Slot()									// Main Revision Details Area
				.VAlign(VAlign_Top)
				.FillWidth(1.f)
				.Padding(4.f, 2.f)
				[
					SNew(SVerticalBox)
					+ SVerticalBox::Slot()									// Username
					.AutoHeight()
					[
						SNew(STextBlock)
						.Text(FText::FromString(Item->CreatedBy.DisplayName))
						.Font(FAppStyle::Get().GetFontStyle("NormalFontBold"))
						.ToolTipText(FText::Format(LOCTEXT("UserId", "Id: {0}"), FText::FromString(Item->CreatedBy.Id)))
						.ColorAndOpacity(Item->bIsCompatible ? EStyleColor::Foreground : EStyleColor::AccentGray)
					]
					+ SVerticalBox::Slot()									// Information line
					.Padding(0.f, 4.f, 0.f, 0.f)
					[
						GetInformationLine().ToSharedRef()
					]
					+ SVerticalBox::Slot()									// Message area
					.AutoHeight()
					.MaxHeight(58.f)
					.Padding(0.f, 4.f)
					[
						SNew(SScrollBox)
						+ SScrollBox::Slot()
						[
							SNew(SMultiLineEditableText)
							.Text(FText::FromString(Item->Message))
							.ToolTipText(FText::FromString(Item->Message))
							.IsReadOnly(true)
							.AutoWrapText(true)
							.SelectWordOnMouseDoubleClick(true)
							.IsReadOnly(true)
						]
					]
					+ SVerticalBox::Slot()									// Assets List area
					.AutoHeight()
					.MaxHeight(350.f)
					.Padding(0.f, 4.f)
					[
						MakeAssetsListPanel()
					]
					+ SVerticalBox::Slot()									// Assets List area
					.AutoHeight()
					.MaxHeight(350.f)
					.Padding(0.f, 4.f)
					[
						MakeThrobberView()
					]
				]
			]
			+ SOverlay::Slot()
			[
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot()
				.FillWidth(1.f)
				[
					SNew(SSpacer)
				]
				+ SHorizontalBox::Slot()									// Copy Button
				.VAlign(VAlign_Top)
				.AutoWidth()
				.Padding(0.f, 0.f)
				[
					SNew(SButton)
					.ContentPadding(FMargin(-7.f, 2.f)) // Intentional negative padding
					.Visibility_Lambda([this]() 
					{ 
						return IsHovered() ? EVisibility::Visible : EVisibility::Collapsed;
					})
					[
						SNew(SImage)
						.Image(this, &SLoreSourceControlBranchHistoryListRow::GetCopyIconForItem)
					]
					.OnClicked_Lambda([this]()
					{
						FPlatformApplicationMisc::ClipboardCopy(*Item->Message);
						return FReply::Handled();
					})
					.ToolTipText(this, &SLoreSourceControlBranchHistoryListRow::GetCopyToolTipForItem)
				]
				+ SHorizontalBox::Slot()									// Sync Button
				.VAlign(VAlign_Top)
				.AutoWidth()
				.Padding(4.f, 0.f, 4.f, 0.f)
				[
					SNew(SButton)
					.ContentPadding(FMargin(-7.f, 2.f)) // Intentional negative padding
					.Visibility_Lambda([this]() 
					{ 
						if (GetNumConflictsRemaining() == 0
							&& IsHovered()
							&& Item->Id != Controller->GetLocalSnapshotId()
							&& IsItemSyncable())
						{
							return EVisibility::Visible;
						}
						return EVisibility::Collapsed;
					})
					[
						SNew(SImage)
						.Image(this, &SLoreSourceControlBranchHistoryListRow::GetSyncIconForItem)
					]
					.OnClicked_Lambda([this]()
					{
						return Controller->SyncTo(Item->Id);
					})
					.ToolTipText(this, &SLoreSourceControlBranchHistoryListRow::GetSyncToolTipForItem)
				]
				+ SHorizontalBox::Slot()					// Restore Button
				.VAlign(VAlign_Top)
				.AutoWidth()
				.Padding(4.f, 0.f, 4.f, 0.f)
				[
					SNew(SButton)
					.ContentPadding(FMargin(-7.f, 2.f)) // Intentional negative padding
					.Visibility_Lambda([this]()
					{
						return GetNumConflictsRemaining() == 0 && IsItemRewound() ? EVisibility::Visible : EVisibility::Collapsed;
					})
					[
						SNew(SImage)
						.Image(this, &SLoreSourceControlBranchHistoryListRow::GetRestoreIconForItem)
					]
					.OnClicked_Lambda([this]()
					{
						return Controller->RestoreAsLatest(RepositoryRoot);
					})
					.ToolTipText(this, &SLoreSourceControlBranchHistoryListRow::GetRestoreToolTipForItem)
				]
			]
		];
}

TSharedPtr<SWidget> SLoreSourceControlBranchHistoryListRow::GetInformationLine()
{
	TSharedPtr<SToolTip> AffectedFilesToolTip = GetAffectedFilesToolTip();

	return SNew(SHorizontalBox)
	+ SHorizontalBox::Slot()							// Creation Date
	.HAlign(HAlign_Left)
	.VAlign(VAlign_Center)
	.Padding(0.f, 1.f, 0.f, 0.f)
	.AutoWidth()
	[
		SNew(STextBlock)
		.Text(FText::AsDateTime(Item->CreatedAt, EDateTimeStyle::Medium, EDateTimeStyle::Short))
		.Font(FAppStyle::Get().GetFontStyle("SmallFont"))
		.ColorAndOpacity(FStyleColors::Hover2)
	]
	+ SHorizontalBox::Slot()							// Separator
	.HAlign(HAlign_Left)
	.AutoWidth()
	.Padding(8.f, 0.f)
	[
		SNew(STextBlock)
		.Text(FText::FromString(TEXT("|")))
	]
	+ SHorizontalBox::Slot()							// File Icon
	.HAlign(HAlign_Left)
	.AutoWidth()
	.Padding(0.f, 5.f, 0.f, 3.f)
	[
		SNew(SImage)
		.Image(FRevisionControlStyleManager::Get().GetBrush("RevisionControl.File"))
		.ToolTip(AffectedFilesToolTip)
	]
	+ SHorizontalBox::Slot()							// Number of files
	.HAlign(HAlign_Left)
	.VAlign(VAlign_Center)
	.AutoWidth()
	.Padding(4.f, 1.f, 4.f, 0.f)
	[
		SNew(STextBlock)
		.Text_Lambda([this]()
		{
			uint32 NumAssets = Controller->GetNumAssetsForSnapshot(RepositoryRoot, Item->Id);
			if (NumAssets > 0)
			{
				return FText::FromString(FString::FromInt(NumAssets));
			}
			return FText::FromString(TEXT("-"));
		})
		.Font(FAppStyle::Get().GetFontStyle("SmallFont"))
		.ColorAndOpacity(FStyleColors::Hover2)
		.ToolTip(AffectedFilesToolTip)
	]
	+ SHorizontalBox::Slot()							// Separator
	.HAlign(HAlign_Left)
	.AutoWidth()
	.Padding(8.f, 0.f)
	[
		SNew(STextBlock)
		.Text(FText::FromString(TEXT("|")))
	]
	+ SHorizontalBox::Slot()							// Disk Size Icon
	.HAlign(HAlign_Left)
	.AutoWidth()
	.Padding(0.f, 5.f, 0.f, 3.f)
	[
		SNew(SImage)
			.Image(FRevisionControlStyleManager::Get().GetBrush("RevisionControl.DiskSize"))
	]
	+ SHorizontalBox::Slot()							// Revision size
	.HAlign(HAlign_Left)
	.VAlign(VAlign_Center)
	.Padding(4.f, 1.f, 4.f, 0.f)
	.AutoWidth()
	[
		SNew(STextBlock)
		.Text_Lambda([this]()
		{
			uint64 NumBytes = Controller->GetNumBytesForSnapshot(RepositoryRoot, Item->Id);
			if (NumBytes > 0)
			{
				return FText::FromString(GetHumanReadableByteSize(NumBytes));
			}
			return FText::FromString(TEXT("-"));
		})
		.Font(FAppStyle::Get().GetFontStyle("SmallFont"))
		.ColorAndOpacity(FStyleColors::Hover2)
	];
}

TSharedPtr<SToolTip> SLoreSourceControlBranchHistoryListRow::GetAffectedFilesToolTip()
{
	return SNew(SAffectedFilesToolTip)
		.NumModified_Lambda([this]() { return NumAssetItemsModified; })
		.NumAdded_Lambda([this]() { return NumAssetItemsAdded; })
		.NumRemoved_Lambda([this]() { return NumAssetItemsRemoved; });
}

FString SLoreSourceControlBranchHistoryListRow::GetHumanReadableByteSize(uint64 InSize)
{
	TArray<FString> Suffixes = { TEXT("B"), TEXT("KiB"), TEXT("MiB"), TEXT("GiB") };

	int32 i = 0;
	double Bytes = (double)InSize;

	constexpr uint16 Divider = 1024;
	constexpr double DoubleDivider = 1024.0;

	const int32 SuffixesCount = Suffixes.Num();

	if (InSize > Divider)
	{
		for (i = 0; (InSize / Divider) > 0 && i < SuffixesCount - 1; i++, InSize /= Divider)
		{
			Bytes = (double)InSize / DoubleDivider;
		}
	}

	if (i != 3) // Only show decimals for Gibibytes
	{
		return FString::Printf(TEXT("%" UINT64_FMT " %s"), (uint64)Bytes, *Suffixes[i]);
	}

	return FString::Printf(TEXT("%.02lf %s"), Bytes, *Suffixes[i]);
}

/** Constructs the list view of the assets list */
TSharedRef<SWidget> SLoreSourceControlBranchHistoryListRow::MakeAssetsListPanel()
{
	TSharedPtr<SHeaderRow> ListViewHeaderRow;
	ListViewHeaderRow = SNew(SHeaderRow);

	ListViewHeaderRow->AddColumn(
		SHeaderRow::Column(SLoreSourceControlBranchHistoryWidgetDefs::ColumnID_AssetFilterLabel)
		.DefaultLabel(FText())
		.FixedWidth(25.f)
	);

	ListViewHeaderRow->AddColumn(
		SHeaderRow::Column(SLoreSourceControlBranchHistoryWidgetDefs::ColumnID_AssetNameLabel)
		.DefaultLabel(LOCTEXT("ColumnLabel_AssetName", "Asset"))
		.FillWidth(1.f)
	);

	ListViewHeaderRow->AddColumn(
		SHeaderRow::Column(SLoreSourceControlBranchHistoryWidgetDefs::ColumnID_AssetStateLabel)
		.DefaultLabel(LOCTEXT("ColumnLabel_AssetState", "State"))
		.FixedWidth(50.f)
	);

	return SNew(SVerticalBox)
		.Visibility_Lambda([this]() { return bPendingRefresh ? EVisibility::Collapsed : EVisibility::Visible; })
		+ SVerticalBox::Slot()
		.FillHeight(1.f)
		.Padding(0.f)
		[
			SAssignNew(AssetsListView, SListView<TSharedPtr<FLoreSourceControlSnapshotAssetsData>>)
			.ListItemsSource(&AssetItems)
			.OnGenerateRow(this, &SLoreSourceControlBranchHistoryListRow::OnGenerateRowForList)
			.OnContextMenuOpening(this, &SLoreSourceControlBranchHistoryListRow::OnGenerateContextMenu)
			.HeaderRow(ListViewHeaderRow)
			.SelectionMode(ESelectionMode::None)
		];
}

/** Constructs the throbber view, when an operation is busy */
TSharedRef<SWidget> SLoreSourceControlBranchHistoryListRow::MakeThrobberView()
{
	return SNew(SVerticalBox)
		.Visibility_Lambda([this]() { return bPendingRefresh ? EVisibility::Visible : EVisibility::Collapsed; })
		+ SVerticalBox::Slot()
		.FillHeight(1.f)
		.HAlign(HAlign_Center)
		.VAlign(VAlign_Center)
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot()
			.FillWidth(1.f)
			.HAlign(HAlign_Center)
			.VAlign(VAlign_Center)
			[
				SNew(SThrobber)
			]
		];
}

bool SLoreSourceControlBranchHistoryListRow::IsItemExpanded() const
{
	return bExpanded;
}

void SLoreSourceControlBranchHistoryListRow::ToggleExpansion()
{
	bExpanded = !bExpanded;

	if (bExpanded)
	{
		bPendingRefresh = true;
		Style = &ExpandedRowStyle;

		Controller->RequestAssetsForSnapshot(RepositoryRoot, Item->Id);
	}
	else
	{
		Style = &UnexpandedRowStyle;
	}
}

int32 SLoreSourceControlBranchHistoryListRow::DoesItemHaveChildren() const
{
	// Simulate children to ensure the SExpanderArrow becomes visible
	return 1;
}

void SLoreSourceControlBranchHistoryListRow::Tick(const FGeometry& AllottedGeometry, const double InCurrentTime, const float InDeltaTime)
{
	STableRow<TSharedPtr<FLoreSourceControlBranchHistoryData>>::Tick(AllottedGeometry, InCurrentTime, InDeltaTime);

	// The line extends the state icon downwards, and a preview draws no state icon to extend.
	if (!bPreviewMode && AssetsListLine.IsValid() && SnapshotRow.IsValid())
	{
		static FSlateNoResource EmptyBrush = FSlateNoResource();

		const float IconStateWidth = 26.0f;
		const float ParentHeight = SnapshotRow->GetDesiredSize().Y;
		const int32 NumImages = FMath::CeilToInt(ParentHeight / IconStateWidth) - 1;

		if (AssetsListLine->NumSlots() == NumImages)
		{
			// No need to redraw the line
			return;
		}

		AssetsListLine->ClearChildren();
		for (int32 Index = 0; Index < NumImages; Index++)
		{
			// Branch points are terminating nodes drawn with an icon that has no line below it,
			// so the expanded line should be empty to match instead of continuing downwards.
			if (IsItemBranchPoint())
			{
				AssetsListLine->AddSlot()
				[
					SNew(SImage)
						.Image(&EmptyBrush)
				];
			}
			// Future revisions on the local branch have no state icon, so they have no line either.
			else if (Item->BranchId == Controller->GetLocalBranchId() && Item->Sequence > Controller->GetLocalSnapshotSequence(RepositoryRoot))
			{
				AssetsListLine->AddSlot()
				[
					SNew(SImage)
						.Image(&EmptyBrush)
				];
			}
			else if (Item->bIsSkipped)
			{
				AssetsListLine->AddSlot()
				[
					SNew(SImage)
					.Image(FRevisionControlStyleManager::Get().GetBrush("RevisionControl.VerticalLineDashed"))
				];
			}
			// The first revision draws a VerticalLineStart icon (terminated at the bottom),
			// so the expanded line should be empty to match.
			else if (Item->Sequence == 1)
			{
				AssetsListLine->AddSlot()
				[
					SNew(SImage)
						.Image(&EmptyBrush)
				];
			}
			else
			{
				AssetsListLine->AddSlot()
				[
					SNew(SImage)
					.Image(FRevisionControlStyleManager::Get().GetBrush("RevisionControl.VerticalLine"))
					.ColorAndOpacity(GetBranchColor())
				];
			}
		}
	}
}

void SLoreSourceControlBranchHistoryListRow::SetItemHovered(TSharedPtr<FLoreSourceControlSnapshotAssetsData> InItem)
{
	AssetItemHovered = InItem;
}

void SLoreSourceControlBranchHistoryListRow::OnSourceControlSnapshotAssetsListMapChanged(const FString& InRepositoryRootChanged, const FString& InRevisionChanged)
{
	// Revision ids can repeat across repositories, so the repository has to match too.
	if (InRevisionChanged != Item->Id || InRepositoryRootChanged != RepositoryRoot)
	{
		// The results that are ready are not for us.
		return;
	}

	bPendingRefresh = false;
	
	AssetItems = Controller->GetAssetsForSnapshot(InRepositoryRootChanged, InRevisionChanged);

	NumAssetItemsModified = 0;
	NumAssetItemsAdded = 0;
	NumAssetItemsRemoved = 0;
	for (auto& AssetItem : AssetItems)
	{
		switch (AssetItem->State)
		{
		case EAssetState::Modified:
			NumAssetItemsModified++;
			break;
		case EAssetState::Added:
			NumAssetItemsAdded++;
			break;
		case EAssetState::Removed:
			NumAssetItemsRemoved++;
			break;
		default:
			checkNoEntry();
			break;
		}
	}

	AssetsListView->RequestListRefresh();
}

int32 SLoreSourceControlBranchHistoryListRow::GetNumConflictsRemaining() const
{
	return Controller->GetNumConflictsRemaining();
}

bool SLoreSourceControlBranchHistoryListRow::IsItemRewound() const
{
	// A preview lists revisions of a repository the controller is not tracking, so the local rewound state says nothing about them.
	return !bPreviewMode && Item->Id == Controller->GetLocalSnapshotId() && Controller->IsRewound();
}

bool SLoreSourceControlBranchHistoryListRow::IsItemCompatible() const
{
	return Item->bIsCompatible;
}

bool SLoreSourceControlBranchHistoryListRow::IsItemOnLocalBranch() const
{
	if (Item->BranchId.Len() > 0)
	{
		const FString& ProjectBranchId = Controller->GetLocalBranchId();
		if (Item->BranchId != ProjectBranchId)
		{
			return false;
		}
	}

	return true;
}

bool SLoreSourceControlBranchHistoryListRow::IsItemBranchPoint() const
{
	return Item->Id == Controller->GetInspectingBranchPoint();
}

bool SLoreSourceControlBranchHistoryListRow::IsItemSyncable() const
{
	// Only the local branch can be synced / rewound to. When inspecting another branch (including the parent)
	// every listed revision is off-branch, so nothing - not even that branch's point - is syncable.
	// A preview offers no actions at all, and its revisions may not even be the inspected repository's.
	return !bPreviewMode
		&& IsItemCompatible()
		&& IsInspectingLocalBranch()
		&& (IsItemOnLocalBranch() || IsItemBranchPoint());
}

bool SLoreSourceControlBranchHistoryListRow::IsItemTextEnabled() const
{
	// Syncability grades the text as actionable, which a preview cannot offer, so it falls back to compatibility.
	return bPreviewMode ? IsItemCompatible() : IsItemSyncable();
}

bool SLoreSourceControlBranchHistoryListRow::IsPreviewMode() const
{
	return bPreviewMode;
}

bool SLoreSourceControlBranchHistoryListRow::IsInspectingLocalBranch() const
{
	return Controller->GetInspectingBranchId() == Controller->GetLocalBranchId();
}

EVisibility SLoreSourceControlBranchHistoryListRow::GetClientRewoundPillVisibility() const
{
	if (IsItemRewound())
	{
		return EVisibility::Visible;
	}
	return EVisibility::Hidden;
}


TSharedRef<ITableRow> SLoreSourceControlBranchHistoryListRow::OnGenerateRowForList(TSharedPtr<FLoreSourceControlSnapshotAssetsData> InItem, const TSharedRef<STableViewBase>& OwnerTable)
{
	TSharedRef<ITableRow> Row =
		SNew(SLoreSourceControlSnapshotAssetsListRow, OwnerTable)
		.Row(SharedThis(this))
		.Controller(Controller)
		.HistoryItem(Item)
		.AssetItem(InItem)
		.SourceControlControls(SourceControlControls);

	return Row;
}

TSharedPtr<SWidget> SLoreSourceControlBranchHistoryListRow::OnGenerateContextMenu()
{
	if (AssetItemHovered.IsValid() && Item->bIsCompatible && !bPreviewMode)
	{
		USourceControlBranchHistoryWidgetContext* SourceControlBranchHistoryWidgetContext = NewObject<USourceControlBranchHistoryWidgetContext>();
		SourceControlBranchHistoryWidgetContext->Controller = Controller;
		SourceControlBranchHistoryWidgetContext->Item.FileName = AssetItemHovered->AbsoluteFilePath;
		SourceControlBranchHistoryWidgetContext->Item.RevisionNumber = FString::Printf(TEXT("%llu"), Item->Sequence);
		SourceControlBranchHistoryWidgetContext->Item.RevisionId = Item->Id;

		FToolMenuContext Context;
		Context.AddObject(SourceControlBranchHistoryWidgetContext);

		if (UToolMenu* GeneratedContextMenu = UToolMenus::Get()->GenerateMenu(SourceControlBranchHistoryContextMenu, Context))
		{
			return UToolMenus::Get()->GenerateWidget(GeneratedContextMenu);
		}
	}

	return SNullWidget::NullWidget;
}

#undef LOCTEXT_NAMESPACE