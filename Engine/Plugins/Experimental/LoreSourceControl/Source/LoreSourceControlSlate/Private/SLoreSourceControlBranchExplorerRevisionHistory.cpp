// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "SLoreSourceControlBranchExplorerRevisionHistory.h"
#include "Brushes/SlateColorBrush.h"
#include "Brushes/SlateRoundedBoxBrush.h"
#include "Containers/StringConv.h"
#include "Containers/StringView.h"
#include "Math/Color.h"
#include "ILoreSourceControlBranchExplorerController.h"
#include "LoreSourceControlStyle.h"
#include "Misc/DateTime.h"
#include "RevisionControlStyle/RevisionControlStyle.h"
#include "SAvatar.h"
#include "SLoreSourceControlBranchHistoryListRow.h"
#include "Styling/AppStyle.h"
#include "Styling/CoreStyle.h"
#include "Styling/ISlateStyle.h"
#include "Styling/SlateColor.h"
#include "Styling/StyleColors.h"
#include "Widgets/Images/SImage.h"
#include "Widgets/Images/SThrobber.h"
#include "Widgets/Input/SHyperlink.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SOverlay.h"
#include "Widgets/Text/STextBlock.h"
#include "Widgets/Views/SHeaderRow.h"
#include "Widgets/Views/STableRow.h"

#define LOCTEXT_NAMESPACE "SLoreSourceControlBranchExplorerRevisionHistory"

namespace BranchExplorerRevisionHistoryDefs
{
	const FName ColumnID_Graph("Graph");
	const FName ColumnID_Revision("Revision");
	const FName ColumnID_Comment("Comment");
	const FName ColumnID_Author("Author");
	const FName ColumnID_Date("Date");

	constexpr float RowHeight = 26.f;

	/** Fraction of the list left to scroll below which the next page is requested */
	constexpr float PaginationThreshold = 0.2f;

	/** Color hashed from the branch ID, the way SAvatar hashes identities */
	FSlateColor GetBranchColor(const FString& InBranchId)
	{
		uint32 HashValue = 5381;
		using FStringUtf8 = TStringConversion<TStringConvert<FString::ElementType, UTF8CHAR>>;
		const FStringUtf8 IdentifierUtf8 = StringCast<UTF8CHAR>(*InBranchId);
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
}

/** Row of the revision history, one widget per column */
class SLoreBranchExplorerRevisionHistoryRow : public SMultiColumnTableRow<TSharedPtr<FLoreBranchExplorerRevisionData>>
{
public:
	SLATE_BEGIN_ARGS(SLoreBranchExplorerRevisionHistoryRow) {}
		SLATE_ARGUMENT(TSharedPtr<FLoreBranchExplorerRevisionData>, Item)
		SLATE_ARGUMENT(EBranchHistoryStateIcon, StateIcon)
		/** Whether the row is the revision the user rewound to, shown even when the state icon is a higher priority one */
		SLATE_ARGUMENT_DEFAULT(bool, IsRewound) { false };
		SLATE_ARGUMENT(FSlateColor, BranchColor)
		SLATE_ARGUMENT(FText, Message)
		SLATE_ARGUMENT(FText, MessageToolTip)
		/** Whether the row content is dimmed, except while the row is selected */
		SLATE_ATTRIBUTE(bool, IsDimmed)
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs, const TSharedRef<STableViewBase>& InOwnerTableView)
	{
		Item = InArgs._Item;
		StateIcon = InArgs._StateIcon;
		bIsRewound = InArgs._IsRewound;
		BranchColor = InArgs._BranchColor;
		Message = InArgs._Message;
		MessageToolTip = InArgs._MessageToolTip;
		IsDimmed = InArgs._IsDimmed;

		SMultiColumnTableRow<TSharedPtr<FLoreBranchExplorerRevisionData>>::Construct(
			FSuperRowType::FArguments()
			.Style(FAppStyle::Get(), "TableView.AlternatingRow"),
			InOwnerTableView);

		// Tints the cells only, the row background and selection keep their colors
		SetColorAndOpacity(TAttribute<FLinearColor>::CreateSP(this, &SLoreBranchExplorerRevisionHistoryRow::GetContentColorAndOpacity));
	}

	virtual TSharedRef<SWidget> GenerateWidgetForColumn(const FName& ColumnName) override
	{
		TSharedRef<SWidget> ColumnContent = SNullWidget::NullWidget;
		const FSlateColor TextColor = Item->bIsSkipped ? FSlateColor::UseSubduedForeground() : FSlateColor::UseForeground();
		FMargin CellPadding(4.f, 0.f);

		if (ColumnName == BranchExplorerRevisionHistoryDefs::ColumnID_Graph)
		{
			ColumnContent = MakeStateIcon();
			// The rewound pill reaches the revision cell, padding is dropped on both sides to keep the icon centered
			if (bIsRewound)
			{
				CellPadding = FMargin(0.f);
			}
		}
		else if (ColumnName == BranchExplorerRevisionHistoryDefs::ColumnID_Revision)
		{
			ColumnContent = MakeRevisionNumber(TextColor);
			if (bIsRewound)
			{
				CellPadding.Left = 0.f;
			}
		}
		else if (ColumnName == BranchExplorerRevisionHistoryDefs::ColumnID_Comment)
		{
			ColumnContent = SNew(STextBlock)
				.Text(Message)
				.ToolTipText(MessageToolTip)
				.ColorAndOpacity(TextColor)
				.OverflowPolicy(ETextOverflowPolicy::Ellipsis);
		}
		else if (ColumnName == BranchExplorerRevisionHistoryDefs::ColumnID_Author)
		{
			ColumnContent = SNew(SHorizontalBox)
				+ SHorizontalBox::Slot()
				.AutoWidth()
				.VAlign(VAlign_Center)
				.Padding(0.f, 2.f, 4.f, 2.f)
				[
					SNew(SAvatar)
					.Identifier(Item->CreatedBy.Id.Replace(TEXT("-"), TEXT("")))
					.Description(Item->CreatedBy.DisplayName)
					.ToolTipText(FText::FromString(Item->CreatedBy.DisplayName))
				]
				+ SHorizontalBox::Slot()
				.VAlign(VAlign_Center)
				.Padding(4.f, 2.f, 0.f, 2.f)
				[
					SNew(STextBlock)
					.Text(FText::FromString(Item->CreatedBy.DisplayName))
					.ColorAndOpacity(TextColor)
					.OverflowPolicy(ETextOverflowPolicy::Ellipsis)
				];
		}
		else if (ColumnName == BranchExplorerRevisionHistoryDefs::ColumnID_Date)
		{
			ColumnContent = SNew(STextBlock)
				.Text(FText::AsDateTime(Item->CreatedAt, EDateTimeStyle::Medium, EDateTimeStyle::Short))
				.ColorAndOpacity(TextColor);
		}

		return SNew(SBox)
			.MinDesiredHeight(BranchExplorerRevisionHistoryDefs::RowHeight)
			.VAlign(VAlign_Center)
			.Padding(CellPadding)
			[
				ColumnContent
			];
	}

private:
	FLinearColor GetContentColorAndOpacity() const
	{
		return (IsDimmed.Get() && !IsSelected()) ? FLinearColor(1.f, 1.f, 1.f, 0.35f) : FLinearColor::White;
	}

	/** Composes the state glyph over the connectors that join it to the neighbor rows */
	TSharedRef<SWidget> MakeStateIcon() const
	{
		const ISlateStyle& RevisionControlStyle = FRevisionControlStyleManager::Get();
		const bool bHasOlderRevisionBelow = StateIcon != EBranchHistoryStateIcon::BranchPoint && Item->Number != 1;

		TSharedRef<SOverlay> Overlay = SNew(SOverlay);
		const auto AddImage = [&Overlay, &RevisionControlStyle](FName BrushName, const FSlateColor& Color)
			{
				Overlay->AddSlot()
				[
					SNew(SImage)
					.Image(RevisionControlStyle.GetBrush(BrushName))
					.ColorAndOpacity(Color)
				];
			};

		switch (StateIcon)
		{
		case EBranchHistoryStateIcon::BranchPoint:
			// Rows run newest first; the index is only known once the row is placed in the list
			Overlay->AddSlot()
			[
				SNew(SImage)
				.Image(RevisionControlStyle.GetBrush("RevisionControl.TailUp"))
				.ColorAndOpacity(BranchColor)
				.Visibility_Lambda(
					[this]()
					{
						return IndexInList > 0 ? EVisibility::Visible : EVisibility::Collapsed;
					})
			];
			AddImage("RevisionControl.Circle", BranchColor);
			AddImage("RevisionControl.BranchGlyph", FLinearColor::White);
			break;
		case EBranchHistoryStateIcon::Conflicted:
			if (bHasOlderRevisionBelow)
			{
				AddImage("RevisionControl.TailDown", BranchColor);
			}
			AddImage("RevisionControl.ConflictedState", FLinearColor::FromSRGBColor(FColor::FromHex("#FFB800")));
			break;
		case EBranchHistoryStateIcon::CheckInAvailable:
			if (bHasOlderRevisionBelow)
			{
				AddImage("RevisionControl.TailDown", BranchColor);
			}
			AddImage("RevisionControl.CheckInAvailable", FLinearColor::FromSRGBColor(FColor::FromHex("#13AFF0")));
			break;
		case EBranchHistoryStateIcon::Rewound:
			if (bHasOlderRevisionBelow)
			{
				AddImage("RevisionControl.TailDown", BranchColor);
			}
			AddImage("RevisionControl.Rewound", BranchColor);
			break;
		case EBranchHistoryStateIcon::CheckCircle:
			if (bHasOlderRevisionBelow)
			{
				AddImage("RevisionControl.TailDown", BranchColor);
			}
			AddImage("RevisionControl.Circle", BranchColor);
			AddImage("RevisionControl.CheckGlyph", FLinearColor::White);
			break;
		case EBranchHistoryStateIcon::RemoteHead:
			AddImage("RevisionControl.VerticalLineEnd", BranchColor);
			break;
		case EBranchHistoryStateIcon::Skipped:
			AddImage("RevisionControl.VerticalLineDashed", FLinearColor::White);
			break;
		case EBranchHistoryStateIcon::Boundary:
			AddImage("RevisionControl.LineCircle", BranchColor);
			break;
		case EBranchHistoryStateIcon::SequenceStart:
			AddImage("RevisionControl.VerticalLineStart", BranchColor);
			break;
		case EBranchHistoryStateIcon::VerticalLine:
			AddImage("RevisionControl.VerticalLine", BranchColor);
			break;
		case EBranchHistoryStateIcon::None:
			break;
		}

		// Keeps the brushes at their native size instead of stretching across the column
		TSharedRef<SWidget> Icon = SNew(SBox)
			.HAlign(HAlign_Center)
			[
				Overlay
			];

		if (!bIsRewound)
		{
			return Icon;
		}

		// Rewound pill starts behind the icon and runs to the cell edge, where the revision cell continues it
		static const FSlateRoundedBoxBrush RewoundPillLeftBrush(FStyleColors::Warning, FVector4(9.5f, 0.f, 0.f, 9.5f), FVector2D(13.f, 19.f));
		static const FSlateRoundedBoxBrush RewoundPillFillBrush(FStyleColors::Warning, FVector4(0.f, 0.f, 0.f, 0.f), FVector2D(1.f, 19.f));
		return SNew(SOverlay)
			+ SOverlay::Slot()
			.VAlign(VAlign_Center)
			[
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot()
				.HAlign(HAlign_Right)
				[
					SNew(SImage)
					.Image(&RewoundPillLeftBrush)
				]
				+ SHorizontalBox::Slot()
				[
					SNew(SImage)
					.Image(&RewoundPillFillBrush)
				]
			]
			+ SOverlay::Slot()
			[
				Icon
			];
	}

	/** Revision number, closing the rewound pill when the row is rewound */
	TSharedRef<SWidget> MakeRevisionNumber(const FSlateColor& InTextColor) const
	{
		TSharedRef<STextBlock> Number = SNew(STextBlock)
			.Text(FText::FromString(FString::Printf(TEXT("%" INT64_FMT), Item->Number)))
			.ColorAndOpacity(bIsRewound ? FStyleColors::AccentBlack : InTextColor);

		if (!bIsRewound)
		{
			return Number;
		}

		static const FSlateRoundedBoxBrush RewoundPillRightBrush(FStyleColors::Warning, FVector4(0.f, 9.5f, 9.5f, 0.f), FVector2D(1.f, 19.f));
		return SNew(SBox)
			.HAlign(HAlign_Left)
			.HeightOverride(19.f)
			[
				SNew(SBorder)
				.BorderImage(&RewoundPillRightBrush)
				.Padding(4.f, 0.f, 8.f, 0.f)
				.VAlign(VAlign_Center)
				[
					Number
				]
			];
	}

	TSharedPtr<FLoreBranchExplorerRevisionData> Item;
	EBranchHistoryStateIcon StateIcon = EBranchHistoryStateIcon::VerticalLine;
	bool bIsRewound = false;
	FSlateColor BranchColor;
	FText Message;
	FText MessageToolTip;
	TAttribute<bool> IsDimmed;
};

void SLoreSourceControlBranchExplorerRevisionHistory::Construct(const FArguments& InArgs)
{
	Controller = InArgs._Controller;
	check(Controller.IsValid());

	Controller->OnBranchSwitched().AddSP(this, &SLoreSourceControlBranchExplorerRevisionHistory::OnBranchSwitched);
	Controller->OnBranchSynced().AddSP(this, &SLoreSourceControlBranchExplorerRevisionHistory::OnBranchSynced);
	Controller->OnBranchHistoryChanged().AddSP(this, &SLoreSourceControlBranchExplorerRevisionHistory::OnBranchHistoryChanged);
	Controller->OnRewoundStateChanged().AddSP(this, &SLoreSourceControlBranchExplorerRevisionHistory::OnRewoundStateChanged);

	HeaderColumnStyle = FAppStyle::Get().GetWidgetStyle<FTableColumnHeaderStyle>("TableView.Header.Column");
	HeaderColumnStyle.SetNormalBrush(FSlateColorBrush(FStyleColors::Panel));

	HeaderRowStyle = FAppStyle::Get().GetWidgetStyle<FHeaderRowStyle>("TableView.Header");
	HeaderRowStyle.SetBackgroundBrush(FSlateColorBrush(FStyleColors::Panel));
	HeaderRowStyle.SetColumnStyle(HeaderColumnStyle);
	HeaderRowStyle.SetLastColumnStyle(HeaderColumnStyle);

	ChildSlot
	[
		// Matches the list background, so the view keeps it while the throbber replaces the list
		SNew(SBorder)
		.BorderImage(FAppStyle::GetBrush("Brushes.Recessed"))
		.Padding(0.f)
		[
			SNew(SVerticalBox)
			+ SVerticalBox::Slot()
			.AutoHeight()
			[
				MakeArchivedBranchBanner()
			]
			+ SVerticalBox::Slot()
			.FillHeight(1.f)
			[
				SNew(SOverlay)
				+ SOverlay::Slot()
				[
					SAssignNew(ListView, SListView<TSharedPtr<FLoreBranchExplorerRevisionData>>)
					.Visibility(this, &SLoreSourceControlBranchExplorerRevisionHistory::GetListVisibility)
					.ListItemsSource(&Items)
					.OnGenerateRow(this, &SLoreSourceControlBranchExplorerRevisionHistory::OnGenerateRow)
					.OnListViewScrolled(this, &SLoreSourceControlBranchExplorerRevisionHistory::OnListViewScrolled)
					.OnSelectionChanged(this, &SLoreSourceControlBranchExplorerRevisionHistory::OnSelectionChanged)
					.SelectionMode(ESelectionMode::Single)
					.HeaderRow
					(
						SNew(SHeaderRow)
						.Style(&HeaderRowStyle)
						+ SHeaderRow::Column(BranchExplorerRevisionHistoryDefs::ColumnID_Graph)
						.DefaultLabel(LOCTEXT("ColumnLabel_Graph", "Graph"))
						.FixedWidth(60.f)
						+ SHeaderRow::Column(BranchExplorerRevisionHistoryDefs::ColumnID_Revision)
						.DefaultLabel(LOCTEXT("ColumnLabel_Revision", "Revision No."))
						.FixedWidth(100.f)
						+ SHeaderRow::Column(BranchExplorerRevisionHistoryDefs::ColumnID_Comment)
						.DefaultLabel(LOCTEXT("ColumnLabel_Comment", "Comment"))
						.FillWidth(1.f)
						+ SHeaderRow::Column(BranchExplorerRevisionHistoryDefs::ColumnID_Author)
						.DefaultLabel(LOCTEXT("ColumnLabel_Author", "Author"))
						.FixedWidth(160.f)
						+ SHeaderRow::Column(BranchExplorerRevisionHistoryDefs::ColumnID_Date)
						.DefaultLabel(LOCTEXT("ColumnLabel_Date", "Date"))
						.FixedWidth(160.f)
					)
				]
				+ SOverlay::Slot()
				.HAlign(HAlign_Center)
				.VAlign(VAlign_Center)
				[
					SNew(SThrobber)
					.Visibility(this, &SLoreSourceControlBranchExplorerRevisionHistory::GetThrobberVisibility)
				]
			]
		]
	];
}

SLoreSourceControlBranchExplorerRevisionHistory::~SLoreSourceControlBranchExplorerRevisionHistory()
{
	if (!IsEngineExitRequested())
	{
		Controller->OnBranchSwitched().RemoveAll(this);
		Controller->OnBranchSynced().RemoveAll(this);
		Controller->OnBranchHistoryChanged().RemoveAll(this);
		Controller->OnRewoundStateChanged().RemoveAll(this);
	}
}

void SLoreSourceControlBranchExplorerRevisionHistory::Tick(const FGeometry& AllottedGeometry, const double InCurrentTime, const float InDeltaTime)
{
	SCompoundWidget::Tick(AllottedGeometry, InCurrentTime, InDeltaTime);

	// Polled as no event reports conflicts or pending changes, the rows are rebuilt so the local revision's icon follows
	const bool bNewHasConflicts = Controller->GetNumConflictsRemaining() > 0;
	const bool bNewHasChangesToCheckIn = Controller->IsRepositoryModified(Controller->GetRepositoryRoot());
	if (bNewHasConflicts != bHasConflicts || bNewHasChangesToCheckIn != bHasChangesToCheckIn)
	{
		bHasConflicts = bNewHasConflicts;
		bHasChangesToCheckIn = bNewHasChangesToCheckIn;
		ListView->RebuildList();
	}

	// Requested here so nothing is fetched while the view is not shown
	const FString BranchId = GetBranchId();
	if (!BranchId.IsEmpty() && BranchId != Controller->GetBranchHistoryBranchId())
	{
		Controller->RequestBranchHistory(BranchId);
		return;
	}

	if (HasPendingRevision())
	{
		ResolvePendingRevision();
	}

	if (bPageRequestInFlight
		|| bReachedLastRevision
		|| Controller->IsBranchHistoryLoading()
		|| Items.IsEmpty())
	{
		return;
	}

	// The scroll event needs a scrollbar, so pages are requested here until the list can scroll, or until the pending revision is listed; it is outdated until the list builds the new rows
	if (!HasPendingRevision() && (ListView->IsPendingRefresh() || ListView->IsScrollbarNeeded()))
	{
		return;
	}

	bPageRequestInFlight = Controller->RequestNextBranchHistoryPage();
	bReachedLastRevision = !bPageRequestInFlight;
	if (bReachedLastRevision && HasPendingRevision())
	{
		ResolvePendingRevision();
	}
}

void SLoreSourceControlBranchExplorerRevisionHistory::ShowRevision(const FString& InBranchId, const FString& InRevisionId)
{
	PendingRevisionBranchId = InBranchId;
	PendingRevisionId = InRevisionId;
	bIsPendingRevisionUnlisted = false;
	ResolvePendingRevision();
}

TSharedRef<ITableRow> SLoreSourceControlBranchExplorerRevisionHistory::OnGenerateRow(TSharedPtr<FLoreBranchExplorerRevisionData> InItem, const TSharedRef<STableViewBase>& InOwnerTable)
{
	const FString RepositoryRoot = Controller->GetRepositoryRoot();
	const FString BranchId = GetBranchId();
	const TSharedPtr<FLoreBranchExplorerBranchData> BranchData = Controller->GetBranchData(BranchId);
	const bool bIsBranchPoint = BranchData.IsValid() && InItem->Id == BranchData->BranchPoint;

	FString SyncedRevisionId;
	uint64 SyncedRevisionNumber = 0;
	const bool bIsCurrentBranch = GetSyncedRevision(SyncedRevisionId, SyncedRevisionNumber);

	// A synced revision can also be listed in another branch's history, where it must not place us on that branch
	const bool bIsSyncedRevision = bIsCurrentBranch && InItem->Id == SyncedRevisionId;
	// The history is fetched from the branch head, so the first row is the head
	const bool bIsHead = !Items.IsEmpty() && Items[0] == InItem;
	// Revision numbers only compare within a branch; the one row from the parent, the branch point, is older anyway
	const bool bIsAheadOfSyncedRevision = bIsCurrentBranch && SyncedRevisionNumber > 0 && static_cast<uint64>(InItem->Number) > SyncedRevisionNumber;

	EBranchHistoryStateIcon StateIcon = EBranchHistoryStateIcon::VerticalLine;
	bool bIsRewound = false;
	if (bIsBranchPoint && !bIsSyncedRevision)
	{
		StateIcon = EBranchHistoryStateIcon::BranchPoint;
	}
	else if (bIsSyncedRevision)
	{
		StateIcon = EBranchHistoryStateIcon::CheckCircle;

		// Working state is shown on the local branch, which changes are checked in to, so a personal branch keeps its check
		if (BranchId == Controller->GetLocalBranchId(RepositoryRoot))
		{
			bIsRewound = Controller->IsRewound();
			if (bHasConflicts)
			{
				StateIcon = EBranchHistoryStateIcon::Conflicted;
			}
			else if (bIsRewound)
			{
				StateIcon = EBranchHistoryStateIcon::Rewound;
			}
			else if (bHasChangesToCheckIn)
			{
				StateIcon = EBranchHistoryStateIcon::CheckInAvailable;
			}
		}
	}
	else if (!bIsCurrentBranch && bIsHead)
	{
		StateIcon = EBranchHistoryStateIcon::RemoteHead;
	}
	else if (bIsAheadOfSyncedRevision)
	{
		StateIcon = EBranchHistoryStateIcon::None;
	}
	else if (InItem->bIsSkipped)
	{
		StateIcon = EBranchHistoryStateIcon::Skipped;
	}
	else
	{
		// Rows run newest first, so the neighbors in the list are the adjacent revisions
		const int32 ItemIndex = Items.Find(InItem);
		const bool bIsNewerSkipped = Items.IsValidIndex(ItemIndex - 1) && Items[ItemIndex - 1]->bIsSkipped;
		const bool bIsOlderSkipped = ItemIndex != INDEX_NONE && Items.IsValidIndex(ItemIndex + 1) && Items[ItemIndex + 1]->bIsSkipped;
		if (bIsNewerSkipped || bIsOlderSkipped)
		{
			StateIcon = EBranchHistoryStateIcon::Boundary;
		}
	}

	FText Message;
	FText MessageToolTip = FText::FromString(InItem->Message);
	if (bIsBranchPoint && !BranchData->IsPersonal())
	{
		Message = FText::Format(
			LOCTEXT("BranchPointMessage", "{0} branched from '{1}' revision {2}"),
			FText::FromString(BranchData->CreatedBy.DisplayName),
			Controller->GetBranchDisplayName(RepositoryRoot, BranchData->ParentId),
			InItem->Number);
		MessageToolTip = Message;
	}
	else
	{
		// Rows are one line high, so multi-line messages are flattened
		FString SingleLineMessage = InItem->Message;
		SingleLineMessage.ReplaceInline(TEXT("\r\n"), TEXT(" "));
		SingleLineMessage.ReplaceInline(TEXT("\n"), TEXT(" "));
		Message = FText::FromString(SingleLineMessage);
	}

	const FSlateColor BranchColor = BranchData.IsValid() && BranchData->IsPersonal()
		? FSlateColor(FLinearColor::FromSRGBColor(FColor::FromHex("#40576F")))
		: BranchExplorerRevisionHistoryDefs::GetBranchColor(BranchId);

	return SNew(SLoreBranchExplorerRevisionHistoryRow, InOwnerTable)
		.Item(InItem)
		.StateIcon(StateIcon)
		.IsRewound(bIsRewound)
		.BranchColor(BranchColor)
		.Message(Message)
		.MessageToolTip(MessageToolTip)
		.IsDimmed(this, &SLoreSourceControlBranchExplorerRevisionHistory::IsBranchArchived);
}

bool SLoreSourceControlBranchExplorerRevisionHistory::GetSyncedRevision(FString& OutRevisionId, uint64& OutRevisionNumber) const
{
	const FString RepositoryRoot = Controller->GetRepositoryRoot();
	const FString BranchId = GetBranchId();
	// On a personal branch both it and its parent count as current, each synced to its own revision
	if (BranchId == Controller->GetBranchId(RepositoryRoot))
	{
		OutRevisionId = Controller->GetRevisionId(RepositoryRoot);
		OutRevisionNumber = Controller->GetRevisionNumber(OutRevisionId);
		return true;
	}
	if (BranchId == Controller->GetLocalBranchId(RepositoryRoot))
	{
		OutRevisionId = Controller->GetCurrentLocalRevisionId(RepositoryRoot);
		OutRevisionNumber = Controller->GetRevisionNumber(OutRevisionId);
		return true;
	}
	return false;
}

void SLoreSourceControlBranchExplorerRevisionHistory::SelectDefaultRevision()
{
	if (Items.IsEmpty())
	{
		return;
	}

	FString SyncedRevisionId;
	uint64 SyncedRevisionNumber = 0;
	GetSyncedRevision(SyncedRevisionId, SyncedRevisionNumber);

	const TSharedPtr<FLoreBranchExplorerRevisionData>* SyncedItem = Items.FindByPredicate([&SyncedRevisionId](const TSharedPtr<FLoreBranchExplorerRevisionData>& InItem)
	{
		return InItem->Id == SyncedRevisionId;
	});
	ListView->SetSelection(SyncedItem != nullptr ? *SyncedItem : Items[0], ESelectInfo::Direct);
}

void SLoreSourceControlBranchExplorerRevisionHistory::ResolvePendingRevision()
{
	// If the selected branch has changed, abort
	if (PendingRevisionBranchId != GetBranchId())
	{
		PendingRevisionId.Empty();
		return;
	}

	// If we haven't requested the target branch's history yet, skip
	if (PendingRevisionBranchId != Controller->GetBranchHistoryBranchId())
	{
		return;
	}

	const TSharedPtr<FLoreBranchExplorerRevisionData>* PendingItem = Items.FindByPredicate([this](const TSharedPtr<FLoreBranchExplorerRevisionData>& InItem)
	{
		return InItem->Id == PendingRevisionId;
	});
	// An empty history that is not loading failed to load its first page
	const bool bIsHistoryOver = bReachedLastRevision || (Items.IsEmpty() && !Controller->IsBranchHistoryLoading());
	if (PendingItem == nullptr && !bIsHistoryOver)
	{
		return;
	}

	PendingRevisionId.Empty();
	SelectionBranchId = PendingRevisionBranchId;
	bHasUserSelection = true;

	// If we finished loading all revisions and don't find it, select nothing; the revision details keep showing it
	if (PendingItem == nullptr)
	{
		bIsPendingRevisionUnlisted = true;
		ListView->ClearSelection();
		return;
	}

	ListView->SetSelection(*PendingItem, ESelectInfo::Direct);
	ListView->RequestScrollIntoView(*PendingItem);
}

bool SLoreSourceControlBranchExplorerRevisionHistory::HasPendingRevision() const
{
	return !PendingRevisionId.IsEmpty();
}

void SLoreSourceControlBranchExplorerRevisionHistory::OnSelectionChanged(TSharedPtr<FLoreBranchExplorerRevisionData> InItem, ESelectInfo::Type InSelectInfo)
{
	// One row is always highlighted, so clearing the selection brings back the default one, unless the pending revision was not listed
	if (!InItem.IsValid())
	{
		if (!bIsPendingRevisionUnlisted)
		{
			bHasUserSelection = false;
			SelectDefaultRevision();
		}
		return;
	}

	bIsPendingRevisionUnlisted = false;
	if (InSelectInfo != ESelectInfo::Direct)
	{
		bHasUserSelection = true;
	}
	Controller->SelectRevision(GetBranchId(), InItem->Id);
}

void SLoreSourceControlBranchExplorerRevisionHistory::OnListViewScrolled(double InScrollOffset)
{
	if (!bPageRequestInFlight && ListView->GetScrollDistanceRemaining().Y < BranchExplorerRevisionHistoryDefs::PaginationThreshold)
	{
		bPageRequestInFlight = Controller->RequestNextBranchHistoryPage();
	}
}

void SLoreSourceControlBranchExplorerRevisionHistory::OnBranchSwitched(const FString& InRepositoryRoot, const FString& InBranchId, const FString& InRevisionId)
{
	// The local branch may be unchanged, as when switching from a personal branch to its parent, so no new history resets the selection
	ListView->RebuildList();
	if (!bHasUserSelection && !HasPendingRevision())
	{
		SelectDefaultRevision();
	}
}

void SLoreSourceControlBranchExplorerRevisionHistory::OnBranchSynced(const FString& InRepositoryRoot, const FString& InRevisionId)
{
	ListView->RebuildList();
	if (!bHasUserSelection && !HasPendingRevision())
	{
		SelectDefaultRevision();
	}
}

void SLoreSourceControlBranchExplorerRevisionHistory::OnRewoundStateChanged(const FString& InRepositoryRoot, bool bInIsRewound)
{
	ListView->RebuildList();
}

TSharedRef<SWidget> SLoreSourceControlBranchExplorerRevisionHistory::MakeArchivedBranchBanner()
{
	return SNew(SBorder)
		.BorderImage(FAppStyle::Get().GetBrush("WhiteBrush"))
		.BorderBackgroundColor(FStyleColors::AccentBlue)
		.HAlign(HAlign_Center)
		.Padding(4.f, 2.f)
		.Clipping(EWidgetClipping::ClipToBounds)
		.Visibility_Lambda([this]() { return IsBranchArchived() ? EVisibility::Visible : EVisibility::Collapsed; })
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot()
			.AutoWidth()
			.VAlign(VAlign_Center)
			[
				SNew(SImage)
				.Image(FRevisionControlStyleManager::Get().GetBrush("RevisionControl.BranchExplorer.Archive"))
				.DesiredSizeOverride(CoreStyleConstants::Icon16x16)
				.ColorAndOpacity(FStyleColors::Black)
			]
			// Fills rather than sizing to content, so a narrow view shortens the message instead of pushing the link out
			+ SHorizontalBox::Slot()
			.FillWidth(1.f)
			.VAlign(VAlign_Center)
			.Padding(8.f, 0.f, 0.f, 0.f)
			[
				SNew(STextBlock)
				.Text(this, &SLoreSourceControlBranchExplorerRevisionHistory::GetArchivedBranchMessage)
				.ToolTipText(this, &SLoreSourceControlBranchExplorerRevisionHistory::GetArchivedBranchMessage)
				.OverflowPolicy(ETextOverflowPolicy::Ellipsis)
				.ColorAndOpacity(FStyleColors::Black)
			]
			+ SHorizontalBox::Slot()
			.AutoWidth()
			.VAlign(VAlign_Center)
			.Padding(8.f, 0.f, 0.f, 0.f)
			[
				SNew(SHyperlink)
				.Style(&FLoreSourceControlBranchHistoryStyle::Get().GetWidgetStyle<FHyperlinkStyle>("DarkHyperlink"))
				.Text(LOCTEXT("ArchivedBranchBannerUnarchive", "Unarchive Branch"))
				.OnNavigate(this, &SLoreSourceControlBranchExplorerRevisionHistory::UnarchiveBranch)
				.Visibility_Lambda([this]() { return CanUnarchiveBranch() ? EVisibility::Visible : EVisibility::Collapsed; })
			]
		];
}

FString SLoreSourceControlBranchExplorerRevisionHistory::GetBranchId() const
{
	return Controller->GetSelectedBranchId();
}

FText SLoreSourceControlBranchExplorerRevisionHistory::GetArchivedBranchMessage() const
{
	return FText::Format(
		LOCTEXT("ArchivedBranchBanner", "{0} branch has been archived."),
		Controller->GetBranchDisplayName(Controller->GetRepositoryRoot(), GetBranchId()));
}

bool SLoreSourceControlBranchExplorerRevisionHistory::IsBranchArchived() const
{
	const TSharedPtr<FLoreBranchExplorerBranchData> BranchData = Controller->GetBranchData(GetBranchId());
	return BranchData.IsValid() && BranchData->bDeletedRemote;
}

bool SLoreSourceControlBranchExplorerRevisionHistory::CanUnarchiveBranch() const
{
	const TSharedPtr<FLoreBranchExplorerBranchData> BranchData = Controller->GetBranchData(GetBranchId());
	return BranchData.IsValid() && Controller->CanUnarchiveBranch(BranchData.ToSharedRef());
}

void SLoreSourceControlBranchExplorerRevisionHistory::UnarchiveBranch()
{
	if (const TSharedPtr<FLoreBranchExplorerBranchData> BranchData = Controller->GetBranchData(GetBranchId()))
	{
		Controller->UnarchiveBranch(BranchData.ToSharedRef());
	}
}

EVisibility SLoreSourceControlBranchExplorerRevisionHistory::GetThrobberVisibility() const
{
	return Controller->IsBranchHistoryLoading() || HasPendingRevision() ? EVisibility::Visible : EVisibility::Collapsed;
}

EVisibility SLoreSourceControlBranchExplorerRevisionHistory::GetListVisibility() const
{
	return Controller->IsBranchHistoryLoading() || HasPendingRevision() ? EVisibility::Collapsed : EVisibility::Visible;
}

void SLoreSourceControlBranchExplorerRevisionHistory::OnBranchHistoryChanged(const FString& InBranchId, const TArray<TSharedPtr<FLoreBranchExplorerRevisionData>>& InRevisions)
{
	if (InBranchId != GetBranchId())
	{
		return;
	}

	Items = InRevisions;
	// A branch whose history is still loading has no revision to show, unless one was asked for
	if (Items.IsEmpty() && !HasPendingRevision())
	{
		Controller->SelectRevision(FString(), FString());
	}

	bPageRequestInFlight = false;
	bReachedLastRevision = false;
	// Cached revisions would keep their rows, whose state icon may be outdated
	ListView->RebuildList();

	// The default follows the synced revision as pages load in, until the user picks another one in this branch
	const TArray<TSharedPtr<FLoreBranchExplorerRevisionData>> SelectedItems = ListView->GetSelectedItems();
	const bool bIsSelectionLost = !bIsPendingRevisionUnlisted && (SelectedItems.IsEmpty() || !Items.Contains(SelectedItems[0]));
	if (InBranchId != SelectionBranchId || bIsSelectionLost)
	{
		SelectionBranchId = InBranchId;
		bHasUserSelection = false;
		bIsPendingRevisionUnlisted = false;
	}
	if (HasPendingRevision())
	{
		ResolvePendingRevision();
	}
	else if (!bHasUserSelection)
	{
		SelectDefaultRevision();
	}
}

#undef LOCTEXT_NAMESPACE
