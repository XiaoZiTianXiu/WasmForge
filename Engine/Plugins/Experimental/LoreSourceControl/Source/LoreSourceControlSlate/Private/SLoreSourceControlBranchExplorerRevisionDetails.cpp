// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "SLoreSourceControlBranchExplorerRevisionDetails.h"
#include "Brushes/SlateRoundedBoxBrush.h"
#include "HAL/PlatformApplicationMisc.h"
#include "ILoreSourceControlBranchExplorerController.h"
#include "Internationalization/Text.h"
#include "RevisionControlStyle/RevisionControlStyle.h"
#include "SAvatar.h"
#include "Styling/AppStyle.h"
#include "Styling/SlateColor.h"
#include "Styling/StyleColors.h"
#include "Widgets/Images/SImage.h"
#include "Widgets/Images/SThrobber.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SScrollBox.h"
#include "Widgets/Layout/SSeparator.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SClassPill.h"
#include "Widgets/SOverlay.h"
#include "Widgets/Text/SMultiLineEditableText.h"
#include "Widgets/Text/STextBlock.h"
#include "Widgets/Views/SHeaderRow.h"
#include "Widgets/Views/STableRow.h"

#define LOCTEXT_NAMESPACE "SLoreSourceControlBranchExplorerRevisionDetails"

namespace BranchExplorerRevisionDetailsDefs
{
	const FName ColumnID_Title("Title");
	const FName ColumnID_Asset("Asset");
	const FName ColumnID_State("State");
}

/** Row of the files changed by the shown revision */
class SLoreBranchExplorerRevisionFileRow : public SMultiColumnTableRow<TSharedPtr<FLoreBranchExplorerRevisionFileData>>
{
public:
	SLATE_BEGIN_ARGS(SLoreBranchExplorerRevisionFileRow) {}
		SLATE_ARGUMENT(TSharedPtr<FLoreBranchExplorerRevisionFileData>, Item)
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs, const TSharedRef<STableViewBase>& InOwnerTableView)
	{
		Item = InArgs._Item;

		SMultiColumnTableRow<TSharedPtr<FLoreBranchExplorerRevisionFileData>>::Construct(
			FSuperRowType::FArguments()
			.Style(FAppStyle::Get(), "TableView.AlternatingRow"),
			InOwnerTableView);
	}

	virtual TSharedRef<SWidget> GenerateWidgetForColumn(const FName& ColumnName) override
	{
		if (ColumnName == BranchExplorerRevisionDetailsDefs::ColumnID_Asset)
		{
			return SNew(SHorizontalBox)
				.ToolTipText(FText::FromString(Item->RelativeFilePath))
				+ SHorizontalBox::Slot()
				.AutoWidth()
				.VAlign(VAlign_Center)
				.Padding(4.f, 8.f)
				[
					SNew(SClassPill)
					.ClassName(Item->AssetType)
					.ToolTipText(FText::FromString(Item->AssetType))
				]
				+ SHorizontalBox::Slot()
				.VAlign(VAlign_Center)
				.Padding(4.f, 0.f, 0.f, 0.f)
				[
					SNew(STextBlock)
					.Text(FText::FromString(Item->Name))
					.OverflowPolicy(ETextOverflowPolicy::Ellipsis)
				];
		}

		if (ColumnName == BranchExplorerRevisionDetailsDefs::ColumnID_State)
		{
			FName StateBrushName;
			FText StateToolTip;
			switch (Item->State)
			{
			case ELoreBranchExplorerFileState::Added:
				StateBrushName = "RevisionControl.BranchHistory.Added";
				StateToolTip = LOCTEXT("FileState_Added", "Added");
				break;
			case ELoreBranchExplorerFileState::Removed:
				StateBrushName = "RevisionControl.BranchHistory.Removed";
				StateToolTip = LOCTEXT("FileState_Removed", "Removed");
				break;
			case ELoreBranchExplorerFileState::Modified:
				StateBrushName = "RevisionControl.BranchHistory.Modified";
				StateToolTip = LOCTEXT("FileState_Modified", "Modified");
				break;
			}

			return SNew(SBox)
				.HAlign(HAlign_Center)
				.VAlign(VAlign_Center)
				[
					SNew(SImage)
					.Image(FRevisionControlStyleManager::Get().GetBrush(StateBrushName))
					.ToolTipText(StateToolTip)
				];
		}

		return SNullWidget::NullWidget;
	}

private:
	TSharedPtr<FLoreBranchExplorerRevisionFileData> Item;
};

void SLoreSourceControlBranchExplorerRevisionDetails::Construct(const FArguments& InArgs)
{
	Controller = InArgs._Controller;
	check(Controller.IsValid());
	OnShowRevisionInOtherViewDelegate = InArgs._OnShowRevisionInOtherView;

	Controller->OnRevisionSelected().AddSP(this, &SLoreSourceControlBranchExplorerRevisionDetails::OnRevisionSelected);
	Controller->OnRevisionDetailsChanged().AddSP(this, &SLoreSourceControlBranchExplorerRevisionDetails::OnRevisionDetailsChanged);

	ChildSlot
	[
		SNew(SBorder)
		.BorderImage(FAppStyle::GetBrush("Brushes.Panel"))
		.Padding(0.f)
		[
			SNew(SVerticalBox)
			+ SVerticalBox::Slot()
			.AutoHeight()
			[
				SNew(SHeaderRow)
				+ SHeaderRow::Column(BranchExplorerRevisionDetailsDefs::ColumnID_Title)
				.DefaultLabel(LOCTEXT("Header", "Revision Details"))
			]
			+ SVerticalBox::Slot()
			.FillHeight(1.f)
			.Padding(12.f, 8.f)
			[
				SNew(SOverlay)
				+ SOverlay::Slot()
				[
					SNew(SVerticalBox)
					.Visibility_Lambda([this]() { return Revision.IsValid() ? EVisibility::Visible : EVisibility::Collapsed; })
					+ SVerticalBox::Slot()
					.AutoHeight()
					[
						SAssignNew(SummaryBox, SBox)
					]
					+ SVerticalBox::Slot()
					.AutoHeight()
					.Padding(0.f, 8.f)
					[
						MakeChangeCounts()
					]
					+ SVerticalBox::Slot()
					.FillHeight(1.f)
					[
						MakeFileList()
					]
				]
				+ SOverlay::Slot()
				.HAlign(HAlign_Center)
				.VAlign(VAlign_Center)
				[
					SNew(SThrobber)
					.Visibility_Lambda([this]() { return IsLoadingRevision() ? EVisibility::Visible : EVisibility::Collapsed; })
				]
			]
		]
	];

	OnRevisionSelected(Controller->GetSelectedRevisionBranchId(), Controller->GetSelectedRevisionId());
}

SLoreSourceControlBranchExplorerRevisionDetails::~SLoreSourceControlBranchExplorerRevisionDetails()
{
	if (!IsEngineExitRequested())
	{
		Controller->OnRevisionSelected().RemoveAll(this);
		Controller->OnRevisionDetailsChanged().RemoveAll(this);
	}
}

void SLoreSourceControlBranchExplorerRevisionDetails::Tick(const FGeometry& AllottedGeometry, const double InCurrentTime, const float InDeltaTime)
{
	SCompoundWidget::Tick(AllottedGeometry, InCurrentTime, InDeltaTime);

	// Requested here so nothing is fetched while the panel is collapsed
	if (bIsDetailsRequestPending)
	{
		bIsDetailsRequestPending = false;
		Controller->RequestRevisionDetails(BranchId, RevisionId);
	}
}

void SLoreSourceControlBranchExplorerRevisionDetails::RefreshDetails()
{
	bIsDetailsRequestPending = true;
}

TSharedRef<SWidget> SLoreSourceControlBranchExplorerRevisionDetails::MakeSummary()
{
	if (!Revision.IsValid())
	{
		return SNullWidget::NullWidget;
	}

	const FText Title = FText::Format(
		LOCTEXT("Title", "{0} @ Revision {1}"),
		Controller->GetBranchDisplayName(Controller->GetRepositoryRoot(), Revision->BranchId),
		FText::FromString(FString::Printf(TEXT("%" INT64_FMT), Revision->Number)));

	const FSlateFontInfo SmallFont = FAppStyle::Get().GetFontStyle("SmallFont");

	return SNew(SVerticalBox)
		+ SVerticalBox::Slot()
		.AutoHeight()
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot()
			.VAlign(VAlign_Center)
			[
				SNew(STextBlock)
				.Text(Title)
				.ToolTipText(Title)
				.Font(FAppStyle::Get().GetFontStyle("NormalFontBold"))
				.OverflowPolicy(ETextOverflowPolicy::Ellipsis)
			]
			+ SHorizontalBox::Slot()
			.AutoWidth()
			.VAlign(VAlign_Center)
			.Padding(4.f, 0.f, 0.f, 0.f)
			[
				SNew(SButton)
				.Visibility(this, &SLoreSourceControlBranchExplorerRevisionDetails::GetHoverActionVisibility)
				.ContentPadding(FMargin(-7.f, 2.f)) // Intentional negative padding
				.ToolTipText_Lambda([this]()
				{
					return Controller->GetCurrentView() == ELoreBranchExplorerView::RevisionHistory
						? LOCTEXT("OpenInGraph_ToolTip", "Open revision in Graph")
						: LOCTEXT("OpenInHistory_ToolTip", "Open revision in Revision History");
				})
				.OnClicked_Lambda([this]()
				{
					OnShowRevisionInOtherViewDelegate.ExecuteIfBound(Revision->BranchId, Revision->Id);
					return FReply::Handled();
				})
				[
					SNew(SImage)
					.Image(FRevisionControlStyleManager::Get().GetBrush("RevisionControl.BranchExplorer.RevisionSwitchView"))
				]
			]
			+ SHorizontalBox::Slot()
			.AutoWidth()
			.VAlign(VAlign_Center)
			.Padding(2.f, 0.f, 0.f, 0.f)
			[
				SNew(SButton)
				.Visibility(this, &SLoreSourceControlBranchExplorerRevisionDetails::GetSyncButtonVisibility)
				.IsEnabled_Lambda([this]()
				{
					return Controller->CanSyncToRevision(RevisionId);
				})
				.ContentPadding(FMargin(-7.f, 2.f)) // Intentional negative padding
				.ToolTipText_Lambda([this, RevisionNumber = Revision->Number]()
				{
					FText ErrorMessage;
					if (!Controller->CanSyncToRevision(RevisionId, &ErrorMessage))
					{
						return ErrorMessage;
					}
					return FText::Format(LOCTEXT("Sync_ToolTip", "Sync your local copy of the project to revision {0}."), RevisionNumber);
				})
				.OnClicked_Lambda([this]()
				{
					Controller->SyncToRevision(RevisionId);
					return FReply::Handled();
				})
				[
					SNew(SImage)
					.Image(FRevisionControlStyleManager::Get().GetBrush("RevisionControl.StatusBar.NotAtLatestRevision"))
				]
			]
			+ SHorizontalBox::Slot()
			.AutoWidth()
			.VAlign(VAlign_Center)
			.Padding(2.f, 0.f, 0.f, 0.f)
			[
				SNew(SButton)
				.Visibility(this, &SLoreSourceControlBranchExplorerRevisionDetails::GetRestoreAsLatestButtonVisibility)
				.ContentPadding(FMargin(-7.f, 2.f)) // Intentional negative padding
				.ToolTipText(LOCTEXT("RestoreAsLatest_ToolTip", "Restore this copy of the project as the latest revision."))
				.OnClicked_Lambda([this]()
				{
					Controller->RestoreAsLatest(RevisionId);
					return FReply::Handled();
				})
				[
					SNew(SImage)
					.Image(FRevisionControlStyleManager::Get().GetBrush("RevisionControl.StatusBar.Promote"))
				]
			]
		]
		+ SVerticalBox::Slot()
		.AutoHeight()
		.Padding(0.f, 6.f, 0.f, 0.f)
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot()
			.AutoWidth()
			.VAlign(VAlign_Center)
			[
				SNew(SAvatar)
				.Identifier(Revision->CreatedBy.Id.Replace(TEXT("-"), TEXT("")))
				.Description(Revision->CreatedBy.DisplayName)
				.ToolTipText(FText::FromString(Revision->CreatedBy.DisplayName))
			]
			+ SHorizontalBox::Slot()
			.VAlign(VAlign_Center)
			.Padding(4.f, 0.f, 0.f, 0.f)
			[
				SNew(STextBlock)
				.Text(FText::FromString(Revision->CreatedBy.DisplayName))
				.Font(SmallFont)
				.OverflowPolicy(ETextOverflowPolicy::Ellipsis)
			]
		]
		+ SVerticalBox::Slot()
		.AutoHeight()
		.Padding(0.f, 4.f, 0.f, 0.f)
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot()
			.AutoWidth()
			.VAlign(VAlign_Center)
			[
				SNew(SImage)
				.Image(FAppStyle::Get().GetBrush("Icons.Calendar"))
				.DesiredSizeOverride(FVector2D(12.f, 12.f))
			]
			+ SHorizontalBox::Slot()
			.AutoWidth()
			.VAlign(VAlign_Center)
			.Padding(4.f, 0.f, 0.f, 0.f)
			[
				SNew(STextBlock)
				.Text(FText::AsDateTime(Revision->CreatedAt, EDateTimeStyle::Medium, EDateTimeStyle::Short))
				.Font(SmallFont)
				.ColorAndOpacity(FSlateColor::UseSubduedForeground())
			]
			+ SHorizontalBox::Slot()
			.AutoWidth()
			.VAlign(VAlign_Center)
			.Padding(8.f, 0.f)
			[
				SNew(STextBlock)
				.Text(FText::FromString(TEXT("|")))
				.Font(SmallFont)
				.ColorAndOpacity(FSlateColor::UseSubduedForeground())
			]
			+ SHorizontalBox::Slot()
			.AutoWidth()
			.VAlign(VAlign_Center)
			[
				SNew(SImage)
				.Image(FRevisionControlStyleManager::Get().GetBrush("RevisionControl.File"))
			]
			+ SHorizontalBox::Slot()
			.AutoWidth()
			.VAlign(VAlign_Center)
			.Padding(4.f, 0.f, 0.f, 0.f)
			[
				SNew(STextBlock)
				.Text_Lambda([this]() { return GetCountText(Files.Num()); })
				.Font(SmallFont)
				.ColorAndOpacity(FSlateColor::UseSubduedForeground())
			]
		]
		+ SVerticalBox::Slot()
		.AutoHeight()
		.Padding(0.f, 8.f, 0.f, 0.f)
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot()
			[
				SNew(SBox)
				.MaxDesiredHeight(126.f)
				[
					SNew(SScrollBox)
					+ SScrollBox::Slot()
					[
						SNew(SMultiLineEditableText)
						.Text(FText::FromString(Revision->Message))
						.IsReadOnly(true)
						.AutoWrapText(true)
						.SelectWordOnMouseDoubleClick(true)
					]
				]
			]
			+ SHorizontalBox::Slot()
			.AutoWidth()
			.VAlign(VAlign_Top)
			.Padding(4.f, 0.f, 0.f, 0.f)
			[
				SNew(SButton)
				.ButtonStyle(FAppStyle::Get(), "SimpleButton")
				.Visibility(this, &SLoreSourceControlBranchExplorerRevisionDetails::GetHoverActionVisibility)
				.ContentPadding(FMargin(2.f))
				.ToolTipText(LOCTEXT("CopyDescription_ToolTip", "Copy revision description."))
				.OnClicked_Lambda([this]()
				{
					if (Revision.IsValid())
					{
						FPlatformApplicationMisc::ClipboardCopy(*Revision->Message);
					}
					return FReply::Handled();
				})
				[
					SNew(SImage)
					.Image(FAppStyle::Get().GetBrush("GenericCommands.Copy"))
				]
			]
		];
}

TSharedRef<SWidget> SLoreSourceControlBranchExplorerRevisionDetails::MakeChangeCounts()
{
	const FSlateFontInfo SmallFont = FAppStyle::Get().GetFontStyle("SmallFont");
	const auto MakeCount = [&SmallFont](TFunction<FText()> InGetCountText, const FSlateColor& InCountColor, const FText& InLabel) -> TSharedRef<SWidget>
	{
		return SNew(SVerticalBox)
			+ SVerticalBox::Slot()
			.AutoHeight()
			.HAlign(HAlign_Center)
			[
				SNew(STextBlock)
				.Text_Lambda(MoveTemp(InGetCountText))
				.Font(SmallFont)
				.ColorAndOpacity(InCountColor)
			]
			+ SVerticalBox::Slot()
			.AutoHeight()
			.HAlign(HAlign_Center)
			[
				SNew(STextBlock)
				.Text(InLabel)
				.Font(SmallFont)
				.ColorAndOpacity(FSlateColor::UseSubduedForeground())
			];
	};

	static const FSlateRoundedBoxBrush BackgroundBrush(FStyleColors::Header, 4.f);
	return SNew(SBorder)
		.BorderImage(&BackgroundBrush)
		.Padding(0.f, 6.f)
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot()
			.FillWidth(1.f)
			[
				MakeCount([this]() { return GetCountText(NumModified); }, FStyleColors::Warning, LOCTEXT("Count_Modified", "Modified"))
			]
			+ SHorizontalBox::Slot()
			.AutoWidth()
			[
				SNew(SSeparator)
				.Orientation(Orient_Vertical)
			]
			+ SHorizontalBox::Slot()
			.FillWidth(1.f)
			[
				MakeCount(
					[this]() { return NumRemoved > 0 ? FText::Format(LOCTEXT("Count_RemovedValue", "-{0}"), NumRemoved) : GetCountText(NumRemoved); },
					FStyleColors::Error,
					LOCTEXT("Count_Removed", "Deleted"))
			]
			+ SHorizontalBox::Slot()
			.AutoWidth()
			[
				SNew(SSeparator)
				.Orientation(Orient_Vertical)
			]
			+ SHorizontalBox::Slot()
			.FillWidth(1.f)
			[
				MakeCount(
					[this]() { return NumAdded > 0 ? FText::Format(LOCTEXT("Count_AddedValue", "+{0}"), NumAdded) : GetCountText(NumAdded); },
					FStyleColors::AccentBlue,
					LOCTEXT("Count_Added", "Added"))
			]
		];
}

TSharedRef<SWidget> SLoreSourceControlBranchExplorerRevisionDetails::MakeFileList()
{
	return SNew(SOverlay)
		+ SOverlay::Slot()
		[
			SAssignNew(FileListView, SListView<TSharedPtr<FLoreBranchExplorerRevisionFileData>>)
			.Visibility_Lambda([this]() { return IsLoadingFiles() ? EVisibility::Collapsed : EVisibility::Visible; })
			.ListItemsSource(&Files)
			.OnGenerateRow(this, &SLoreSourceControlBranchExplorerRevisionDetails::OnGenerateFileRow)
			.SelectionMode(ESelectionMode::None)
			.HeaderRow
			(
				SNew(SHeaderRow)
				+ SHeaderRow::Column(BranchExplorerRevisionDetailsDefs::ColumnID_Asset)
				.DefaultLabel(LOCTEXT("ColumnLabel_Asset", "Asset"))
				.FillWidth(1.f)
				+ SHeaderRow::Column(BranchExplorerRevisionDetailsDefs::ColumnID_State)
				.DefaultLabel(LOCTEXT("ColumnLabel_State", "State"))
				.FixedWidth(50.f)
				.HAlignHeader(HAlign_Center)
			)
		]
		+ SOverlay::Slot()
		.HAlign(HAlign_Center)
		.VAlign(VAlign_Center)
		[
			SNew(SThrobber)
			.Visibility_Lambda([this]() { return IsLoadingFiles() ? EVisibility::Visible : EVisibility::Collapsed; })
		];
}

TSharedRef<ITableRow> SLoreSourceControlBranchExplorerRevisionDetails::OnGenerateFileRow(TSharedPtr<FLoreBranchExplorerRevisionFileData> InItem, const TSharedRef<STableViewBase>& InOwnerTable)
{
	return SNew(SLoreBranchExplorerRevisionFileRow, InOwnerTable)
		.Item(InItem);
}

void SLoreSourceControlBranchExplorerRevisionDetails::OnRevisionSelected(const FString& InBranchId, const FString& InRevisionId)
{
	BranchId = InBranchId;
	RevisionId = InRevisionId;
	RefreshDetails();
	UpdateDetailsView();
}

void SLoreSourceControlBranchExplorerRevisionDetails::OnRevisionDetailsChanged(const FString& InRevisionId)
{
	if (InRevisionId == RevisionId)
	{
		UpdateDetailsView();
	}
}

void SLoreSourceControlBranchExplorerRevisionDetails::UpdateDetailsView()
{
	const TSharedPtr<FLoreBranchExplorerRevisionData> NewRevision = Controller->FindRevision(BranchId, RevisionId);
	if (NewRevision != Revision)
	{
		Revision = NewRevision;
		SummaryBox->SetContent(MakeSummary());
	}

	Files = Revision.IsValid() && Revision->Files.IsSet() ? Revision->Files.GetValue() : TArray<TSharedPtr<FLoreBranchExplorerRevisionFileData>>();

	NumModified = 0;
	NumRemoved = 0;
	NumAdded = 0;
	for (const TSharedPtr<FLoreBranchExplorerRevisionFileData>& File : Files)
	{
		switch (File->State)
		{
		case ELoreBranchExplorerFileState::Modified:
			++NumModified;
			break;
		case ELoreBranchExplorerFileState::Removed:
			++NumRemoved;
			break;
		case ELoreBranchExplorerFileState::Added:
			++NumAdded;
			break;
		}
	}

	FileListView->RequestListRefresh();
}

bool SLoreSourceControlBranchExplorerRevisionDetails::IsLoadingRevision() const
{
	return !Revision.IsValid() && !RevisionId.IsEmpty() && (bIsDetailsRequestPending || Controller->IsRevisionLoading(RevisionId));
}

bool SLoreSourceControlBranchExplorerRevisionDetails::IsLoadingFiles() const
{
	// A revision fetched on its own has its files fetched once it arrives
	return !RevisionId.IsEmpty()
		&& !(Revision.IsValid() && Revision->Files.IsSet())
		&& (bIsDetailsRequestPending || Controller->IsRevisionLoading(RevisionId) || Controller->IsRevisionFilesLoading(RevisionId));
}

EVisibility SLoreSourceControlBranchExplorerRevisionDetails::GetSyncButtonVisibility() const
{
	const FString RepositoryRoot = Controller->GetRepositoryRoot();
	// On a personal branch, it is synced to its own revision apart from the one of the local branch
	const bool bIsSyncedRevision = RevisionId == Controller->GetCurrentLocalRevisionId(RepositoryRoot) || RevisionId == Controller->GetRevisionId(RepositoryRoot);
	// Only the local branch and the personal branch backing it up are synced to, so any other branch offers no sync
	const bool bIsSyncableBranch = BranchId == Controller->GetLocalBranchId(RepositoryRoot) || BranchId == Controller->GetBranchId(RepositoryRoot);
	return !bIsSyncedRevision && bIsSyncableBranch ? GetHoverActionVisibility() : EVisibility::Collapsed;
}

EVisibility SLoreSourceControlBranchExplorerRevisionDetails::GetRestoreAsLatestButtonVisibility() const
{
	const bool bIsRewoundRevision = Controller->IsRewound() && RevisionId == Controller->GetCurrentLocalRevisionId(Controller->GetRepositoryRoot());
	return bIsRewoundRevision && Controller->GetNumConflictsRemaining() == 0 ? GetHoverActionVisibility() : EVisibility::Collapsed;
}

EVisibility SLoreSourceControlBranchExplorerRevisionDetails::GetHoverActionVisibility() const
{
	// Hidden rather than collapsed so the title and description don't reflow on hover
	return IsHovered() ? EVisibility::Visible : EVisibility::Hidden;
}

FText SLoreSourceControlBranchExplorerRevisionDetails::GetCountText(int32 InCount) const
{
	return IsLoadingFiles() ? FText::FromString(TEXT("-")) : FText::AsNumber(InCount);
}

#undef LOCTEXT_NAMESPACE
