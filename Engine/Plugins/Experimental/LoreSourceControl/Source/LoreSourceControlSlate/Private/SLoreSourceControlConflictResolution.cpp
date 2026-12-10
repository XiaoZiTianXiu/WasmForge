// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "SLoreSourceControlConflictResolution.h"
#include "LoreSourceControlConflictResolution.h"
#include "Brushes/SlateRoundedBoxBrush.h"
#include "Brushes/SlateColorBrush.h"
#include "Widgets/Images/SLayeredImage.h"
#include "Widgets/Images/SThrobber.h"
#include "Widgets/Layout/SExpandableArea.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SSpacer.h"
#include "Widgets/Views/SListView.h"
#include "Widgets/Views/STableRow.h"
#include "Widgets/Views/SExpandableListView.h"
#include "Widgets/Text/STextBlock.h"
#include "Widgets/SCompoundWidget.h"
#include "Widgets/SNullWidget.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SThumbnailSmall.h"
#include "Widgets/SThumbnailLarge.h"
#include "SAvatar.h"
#include "Styling/SlateStyleRegistry.h"
#include "Styling/StyleColors.h"
#include "SPrimaryButton.h"
#include "ISourceControlModule.h"
#include "ISourceControlProvider.h"
#include "SourceControlProviders.h"

#define LOCTEXT_NAMESPACE "SLoreSourceControlConflictResolution"

/** Definitions */
namespace SLoreSourceControlConflictResolutionWidgetDefs
{
	const FName ColumnID_ExpandLabel("Expand");
	const FName ColumnID_AssetLabel("Asset");
	const FName ColumnID_MineTheirsLabel("MineTheirs");

	const FName ColumnID_Key("Key");
	const FName ColumnID_Mine("Mine");
	const FName ColumnID_Theirs("Theirs");

	const int32 Property_MaxLength = 384;
	const float Property_ItemHeight = 21.f;

	const float SparseRow_ItemHeight = 57.f;
}

/** Forward declarations */
class SLoreSourceControlConflictResolutionWidget;
class SLoreSourceControlConflictResolutionListRow;
class SLoreSourceControlConflictResolutionPropertyListRow;

/** Delegates */
DECLARE_DELEGATE_TwoParams(FOnResolveStateChanged, const TSharedPtr<FLoreSourceControlConflictData>&, EConflictResolveState);

DECLARE_DELEGATE_OneParam(FOnItemAction, const TSharedPtr<FLoreSourceControlConflictData>&);

/** Helper: Struct for holding 'key' / 'mine' / 'theirs' info */
struct FKeyMineTheirs
{
	FText Key;
	FText Mine;
	FText Theirs;

	bool bAutoWordWrap = false;
};

bool operator < (const TSharedPtr<FKeyMineTheirs>& A, const TSharedPtr<FKeyMineTheirs>& B)
{
	return A->Key.CompareTo(B->Key) < 0;
}

/** Widget: ListRow for key / mine theirs list view */
class SLoreSourceControlConflictResolutionPropertyListRow : public SMultiColumnTableRow<TSharedPtr<FKeyMineTheirs>>
{
public:
	SLATE_BEGIN_ARGS(SLoreSourceControlConflictResolutionPropertyListRow) {}

		SLATE_ARGUMENT(TSharedPtr<FKeyMineTheirs>, Item)

	SLATE_END_ARGS()

	/** Construct function for this widget. */
	void Construct(const FArguments& InArgs, const TSharedRef<STableViewBase>& InOwnerTableView)
	{
		Item = InArgs._Item;

		const FSuperRowType::FArguments Args = FSuperRowType::FArguments()
			.Style(FAppStyle::Get(), "TableView.AlternatingRow");

		SMultiColumnTableRow<TSharedPtr<FKeyMineTheirs>>::Construct(Args, InOwnerTableView);
	}

	virtual TSharedRef<SWidget> GenerateWidgetForColumn(const FName& ColumnName) override
	{
		TSharedPtr<SWidget> ItemContentWidget;
		if (ColumnName == SLoreSourceControlConflictResolutionWidgetDefs::ColumnID_Key)
		{
			ItemContentWidget = SNew(SHorizontalBox)
				+ SHorizontalBox::Slot()
				.AutoWidth()
				.Padding(FMargin(22.f, 2.f, 2.f, 2.f))
				[
					SNew(SBox)
					.HeightOverride(SLoreSourceControlConflictResolutionWidgetDefs::Property_ItemHeight)
					.VAlign(VAlign_Center)
					[
						SNew(STextBlock)
						.Text(Item->Key)
						.Font(FCoreStyle::GetDefaultFontStyle("Regular", 8))
					]
				];
		}
		if (ColumnName == SLoreSourceControlConflictResolutionWidgetDefs::ColumnID_Mine)
		{
			int32 MaxLength = SLoreSourceControlConflictResolutionWidgetDefs::Property_MaxLength;

			FString Text = Item->Mine.ToString();
			if (Text.Len() > MaxLength)
			{
				Text = Text.Left(MaxLength - 3) + TEXT("...");
			}

			ItemContentWidget = SNew(SHorizontalBox)
				+ SHorizontalBox::Slot()
				.AutoWidth()
				.Padding(FMargin(2.f))
				[
					SNew(SBox)
					.HeightOverride(SLoreSourceControlConflictResolutionWidgetDefs::Property_ItemHeight)
					.VAlign(VAlign_Center)
					[
						SNew(STextBlock)
						.Text(FText::FromString(Text))
						.ToolTipText(Item->Mine)
						.AutoWrapText(Item->bAutoWordWrap)
					]
				];
		}
		if (ColumnName == SLoreSourceControlConflictResolutionWidgetDefs::ColumnID_Theirs)
		{
			int32 MaxLength = SLoreSourceControlConflictResolutionWidgetDefs::Property_MaxLength;

			FString Text = Item->Theirs.ToString();
			if (Text.Len() > MaxLength)
			{
				Text = Text.Left(MaxLength - 3) + TEXT("...");
			}

			ItemContentWidget = SNew(SHorizontalBox)
				+ SHorizontalBox::Slot()
				.Padding(FMargin(2.f))
				[
					SNew(SBox)
					.MinDesiredHeight(SLoreSourceControlConflictResolutionWidgetDefs::Property_ItemHeight)
					.VAlign(VAlign_Center)
					[
						SNew(STextBlock)
						.Text(FText::FromString(Text))
						.ToolTipText(Item->Theirs)
						.AutoWrapText(Item->bAutoWordWrap)
					]
				];
		}

		return ItemContentWidget.ToSharedRef();
	}

private:
	/** The item associated with this row. */
	TSharedPtr<FKeyMineTheirs> Item;
};

/** Widget: ListRow for main list view */
class SLoreSourceControlConflictResolutionListRow : public STableRow<TSharedPtr<FLoreSourceControlConflictData>>
{
public:
	SLATE_BEGIN_ARGS(SLoreSourceControlConflictResolutionListRow) {}

		SLATE_ARGUMENT(TSharedPtr<SLoreSourceControlConflictResolutionWidget>, ConflictWidget)
		SLATE_ARGUMENT(TSharedPtr<ILoreSourceControlConflictResolutionController>, Controller);
		SLATE_ARGUMENT(TSharedPtr<FLoreSourceControlConflictData>, Item)
		SLATE_ATTRIBUTE(bool, IsVisibleSeperator)
		SLATE_ATTRIBUTE(EConflictResolveState, ResolveState)
		SLATE_EVENT(FOnResolveStateChanged, OnResolveStateChanged)
		SLATE_EVENT(FOnItemAction, OnDiff)
		SLATE_EVENT(FOnItemAction, OnFocusViewport)
		SLATE_EVENT(FOnItemAction, OnFocusContentBrowser)
		SLATE_EVENT(FOnItemAction, OnFocusReferenceViewer)

	SLATE_END_ARGS()

	using FTableRowArgs = typename STableRow<TSharedPtr<FLoreSourceControlConflictData>>::FArguments;

	/** Construct function for this widget. */
	void Construct(const FArguments& InArgs, const TSharedRef<STableViewBase>& InOwnerTableView)
	{
		ConflictWidget = InArgs._ConflictWidget;
		ListWidget = InOwnerTableView;
		Controller = InArgs._Controller;
		Item = InArgs._Item;
		ResolveState = InArgs._ResolveState;
		OnResolveStateChanged = InArgs._OnResolveStateChanged;
		OnDiff = InArgs._OnDiff;
		OnFocusViewport = InArgs._OnFocusViewport;
		OnFocusContentBrowser = InArgs._OnFocusContentBrowser;
		OnFocusReferenceViewer = InArgs._OnFocusReferenceViewer;

		STableRow<TSharedPtr<FLoreSourceControlConflictData>>::Construct(
			FTableRowArgs()
			.Content()
			[
				SNew(SVerticalBox)
				+ SVerticalBox::Slot() // 4px separator between mergeable/non-mergeable files.
				.AutoHeight()
				[
					SNew(SBorder)
					.Padding(0.f, 4.f, 0.f, 0.f)
					.BorderImage(FAppStyle::GetBrush("WhiteBrush"))
					.BorderBackgroundColor(FStyleColors::Panel)
					.Visibility_Lambda([IsVisibleSeparator = InArgs._IsVisibleSeperator]() { return IsVisibleSeparator.Get() ? EVisibility::Visible : EVisibility::Collapsed; })
				]
				+ SVerticalBox::Slot() // 1px black line under mergeable/non-mergeable separator.
				.AutoHeight()
				.Padding(0.f)
				[
					SNew(SHorizontalBox)
					+ SHorizontalBox::Slot()
					.FillWidth(1.f)
					[
						SNew(SBorder)
						.Padding(0.f)
						.BorderImage(FAppStyle::GetBrush("WhiteBrush"))
						.BorderBackgroundColor(FStyleColors::Black)
						.Visibility_Lambda([IsVisibleSeparator = InArgs._IsVisibleSeperator]() { return IsVisibleSeparator.Get() ? EVisibility::Visible : EVisibility::Collapsed; })
						[
							SNew(SBox)
							.HeightOverride(1.f)
						]
					]
				]
				+ SVerticalBox::Slot()
				.AutoHeight()
				.Padding(4.f)
				[
					SAssignNew(SparseRow, SHorizontalBox)
				]
				+ SVerticalBox::Slot()
				.AutoHeight()
				.Padding(4.f)
				[
					SNew(SBox)
					.Padding(0.f)
					.Visibility_Lambda([this]() { return IsItemExpanded() ? EVisibility::Visible : EVisibility::Collapsed; })
					[
						SAssignNew(ExpandedRow, SHorizontalBox)
					]
				]
				+ SVerticalBox::Slot() // 1px black line under each row.
				.AutoHeight()
				.Padding(0.f)
				[
					SNew(SHorizontalBox)
					+ SHorizontalBox::Slot()
					.FillWidth(1.f)
					[
						SNew(SBorder)
						.Padding(0.f)
						.BorderImage(FAppStyle::GetBrush("WhiteBrush"))
						.BorderBackgroundColor(FStyleColors::Black)
						[
							SNew(SBox)
							.HeightOverride(1.f)
						]
					]
				]
			], InOwnerTableView);

		GenerateStyles();
		GenerateSummaryData();
		GenerateModifiedData();
		GenerateSparseRow(InOwnerTableView->GetHeaderRow().ToSharedRef());
		GenerateExpandedRow(InOwnerTableView->GetHeaderRow().ToSharedRef());
	}

	/** Generates styles used by the widgets */
	void GenerateStyles()
	{
		VSCodeButtonStyle = FAppStyle::Get().GetWidgetStyle<FButtonStyle>("Button");
		VSCodeButtonStyle.SetNormalPadding(FMargin(3.f, 3.f, 3.f, 3.f));
		VSCodeButtonStyle.SetPressedPadding(FMargin(3.f, 4.f, 3.f, 2.f));

		ExpandableAreaStyle = FExpandableAreaStyle();
		ExpandableAreaStyle.SetCollapsedImage(FSlateColorBrush(FLinearColor::Transparent));
		ExpandableAreaStyle.SetExpandedImage(FSlateColorBrush(FLinearColor::Transparent));

		ExpandableButtonStyle = FAppStyle::Get().GetWidgetStyle<FButtonStyle>("SimpleButton");
	#if WITH_EDITOR
		ExpandableButtonStyle.SetHovered(*FAppStyle::Get().GetBrush("ProjectBrowser.ProjectTile.DropShadow"));
		ExpandableButtonStyle.SetPressed(*FAppStyle::Get().GetBrush("ProjectBrowser.ProjectTile.DropShadow"));
	#else
		ExpandableButtonStyle.SetHovered(FSlateNoResource());
		ExpandableButtonStyle.SetPressed(FSlateNoResource());
	#endif
	}

	/** Generates rows to display in the 'Summary' expandable area. */
	void GenerateSummaryData()
	{
		SummaryData.Add(MakeShared<FKeyMineTheirs>(FKeyMineTheirs{
			LOCTEXT("Summary_Size", "Size"),
			Item->Mine.bDeleted == false ? FText::AsMemory(Item->Mine.Size) : FText::GetEmpty(),
			Item->Theirs.bDeleted == false ? FText::AsMemory(Item->Theirs.Size) : FText::GetEmpty(),
		}));
		SummaryData.Add(MakeShared<FKeyMineTheirs>(FKeyMineTheirs{
			LOCTEXT("Summary_Date", "Date"),
			Item->Mine.bDeleted == false ? FText::AsDateTime(Item->Mine.DateModified) : FText::GetEmpty(),
			Item->Theirs.bDeleted == false ? FText::AsDateTime(Item->Theirs.DateModified) : FText::GetEmpty()
		}));
		SummaryData.Add(MakeShared<FKeyMineTheirs>(FKeyMineTheirs{
			LOCTEXT("Summary_SnapshotID", "Revision ID"),
			Item->Mine.RevisionId != FString() ? FText::FromString(FString::Printf(TEXT("%llu"), Item->Mine.RevisionSequence)) : FText::GetEmpty(),
			Item->Theirs.RevisionId != FString() ? FText::FromString(FString::Printf(TEXT("%llu"), Item->Theirs.RevisionSequence)) : FText::GetEmpty()
		}));
		SummaryData.Add(MakeShared<FKeyMineTheirs>(FKeyMineTheirs{
			LOCTEXT("Summary_SnapshotDescription", "Description"),
			FText::FromString(Item->Mine.RevisionDescription),
			FText::FromString(Item->Theirs.RevisionDescription),
			/*bAutoWordWrap=*/true
		}));
	}

	/** Generates rows to display in the 'Modified' expandable area. */
	void GenerateModifiedData()
	{
		// If 'Mine' or 'Theirs' is deleted, there is no point in displaying tag differences.
		if (Item->Mine.bDeleted || Item->Theirs.bDeleted)
		{
			return;
		}

		// Tag contained in 'Mine', but missing from 'Theirs'.
		for (const TPair<FString, FString>& Entry : Item->Mine.Tags)
		{
			const FString& Key = Entry.Key;
			const FString& Mine = Entry.Value;

			if (!Item->Theirs.Tags.Contains(Key))
			{
				ModifiedData.Add(MakeShared<FKeyMineTheirs>(FKeyMineTheirs{
					FText::FromString(Key),
					FText::FromString(Mine),
					FText::GetEmpty()
				}));
			}
		}

		// Tag contained in 'Theirs', but missing from 'Mine'.
		for (const TPair<FString, FString>& Entry : Item->Theirs.Tags)
		{
			const FString& Key = Entry.Key;
			const FString& Theirs = Entry.Value;

			if (!Item->Mine.Tags.Contains(Key))
			{
				ModifiedData.Add(MakeShared<FKeyMineTheirs>(FKeyMineTheirs{
					FText::FromString(Key),
					FText::GetEmpty(),
					FText::FromString(Theirs),
				}));
			}
		}

		// Tag contained in both but different.
		for (const TPair<FString, FString>& Entry : Item->Mine.Tags)
		{
			const FString& Key = Entry.Key;
			const FString& Mine = Entry.Value;

			if (const FString* TheirsPtr = Item->Theirs.Tags.Find(Key))
			{
				FString Theirs = *TheirsPtr;
				if (Mine != Theirs)
				{
					ModifiedData.Add(MakeShared<FKeyMineTheirs>(FKeyMineTheirs{
						FText::FromString(Key),
						FText::FromString(Mine),
						FText::FromString(Theirs)
					}));
				}
			}
		}

		// Sort the resulting array.
		ModifiedData.Sort();
	}

	virtual void GenerateSparseRow(const TSharedRef<SHeaderRow>& InColumnHeaders)
	{
		SparseRow->ClearChildren();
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

					SparseRow->AddSlot()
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
					SparseRow->AddSlot()
						.AutoWidth()
						[
							SNew(SBox)
							.WidthOverride(Column.Width.Get())
							.HAlign(Column.CellHAlignment)
							.VAlign(Column.CellVAlignment)
							.Clipping(EWidgetClipping::OnDemand)
							.MinDesiredHeight_Lambda(
								[this]()
								{
									return bExpanded ? 0 : SLoreSourceControlConflictResolutionWidgetDefs::SparseRow_ItemHeight;
								}
							)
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

					SparseRow->AddSlot()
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

	virtual void GenerateExpandedRow(const TSharedRef<SHeaderRow>& InColumnHeaders)
	{
		const auto NormalizeUserId = [](const FString& UserId)
		{
			return UserId.Replace(TEXT("-"), TEXT(""));
		};

		ExpandedRow->ClearChildren();
		const TIndirectArray<SHeaderRow::FColumn>& Columns = InColumnHeaders->GetColumns();
		const int32 NumColumns = Columns.Num();

		// ColumnID_ExpandLabel
		ExpandedRow->AddSlot()
			.AutoWidth()
			[
				SNew(SBox)
				.WidthOverride(Columns[0].Width.Get())
				.HAlign(Columns[0].CellHAlignment)
				.VAlign(Columns[0].CellVAlignment)
				.Clipping(EWidgetClipping::OnDemand)
			];

		// Remaining column spans over 
		//   ColumnID_AssetLabel
		//   ColumnID_MineTheirsLabel
		ExpandedRow->AddSlot()
			.FillWidth(1.f)
			[
				SNew(SVerticalBox)
				+ SVerticalBox::Slot()
				.AutoHeight()
				.Padding(0.f, 0.f, 0.f, 8.f)
				[
					SNew(SHorizontalBox)
					+ SHorizontalBox::Slot()
					.AutoWidth()
					.HAlign(HAlign_Left)
					.Padding(0.f, 0.f, 4.f, 0.f)
					[
						SNew(SHorizontalBox)
						+ SHorizontalBox::Slot()
						.FillWidth(1.f)
						[
							SNew(SButton)
							.ContentPadding(FMargin(0.f, 0.f, 2.f, 2.f))
							.ButtonStyle(&ExpandableButtonStyle)
							.OnClicked(this, &SLoreSourceControlConflictResolutionListRow::OnClickedMine)
							.ToolTipText(LOCTEXT("ToolTip_Mine", "Keep current version."))
							[
								SNew(SBorder)
								.Padding(4.f)
								.BorderImage(FAppStyle::GetBrush("WhiteBrush"))
								.BorderBackgroundColor(this, &SLoreSourceControlConflictResolutionListRow::GetMineBackgroundColorExpanded)
								[
									SNew(SThumbnailLarge)
									.UserId(NormalizeUserId(Item->Mine.UserId))
									.UserName(Item->Mine.UserName)
									.AssetClass(Item->Mine.AssetClass)
									.AssetColor(GetMineAssetColor())
									.ThumbnailPath(Item->Mine.ThumbFileName)
									.DateModified(Item->Mine.DateModified)
									.IsYou(true)
									.IsDeleted(Item->Mine.bDeleted)
									.IsLoaded(this, &SLoreSourceControlConflictResolutionListRow::IsLoadedMine)
									.IsChecked(this, &SLoreSourceControlConflictResolutionListRow::IsCheckedMineCheckBoxState)
									.IsEnabledDiff(this, &SLoreSourceControlConflictResolutionListRow::IsEnabledMineDiff)
									.IsEnabledFocusViewport(this, &SLoreSourceControlConflictResolutionListRow::IsEnabledMineFocusViewport)
									.IsEnabledFocusContentBrowser(this, &SLoreSourceControlConflictResolutionListRow::IsEnabledMineFocusContentBrowser)
									.IsEnabledFocusReferenceViewer(this, &SLoreSourceControlConflictResolutionListRow::IsEnabledMineFocusReferenceViewer)
									.IsVisibleDiff(this, &SLoreSourceControlConflictResolutionListRow::IsCheckedMineCheckBoxState)
									.IsVisibleFocusViewport(this, &SLoreSourceControlConflictResolutionListRow::IsCheckedMineCheckBoxState)
									.IsVisibleFocusContentBrowser(this, &SLoreSourceControlConflictResolutionListRow::IsCheckedMineCheckBoxState)
									.IsVisibleFocusReferenceViewer(this, &SLoreSourceControlConflictResolutionListRow::IsCheckedMineCheckBoxState)
									.OnClickedDiff(this, &SLoreSourceControlConflictResolutionListRow::OnClickedDiff)
									.OnClickedFocusViewport(this, &SLoreSourceControlConflictResolutionListRow::OnClickedFocusViewport)
									.OnClickedFocusContentBrowser(this, &SLoreSourceControlConflictResolutionListRow::OnClickedFocusContentBrowser)
									.OnClickedFocusReferenceViewer(this, &SLoreSourceControlConflictResolutionListRow::OnClickedFocusReferenceViewer)
									.OnCheckStateChanged(this, &SLoreSourceControlConflictResolutionListRow::OnMineCheckBoxStateChanged)
								]
							]
						]
					]
					+ SHorizontalBox::Slot()
					.AutoWidth()
					.HAlign(HAlign_Left)
					.Padding(4.f, 0.f, 0.f, 0.f)
					[
						SNew(SHorizontalBox)
						+ SHorizontalBox::Slot()
						.FillWidth(1.f)
						[
							SNew(SButton)
							.ContentPadding(FMargin(0.f, 0.f, 2.f, 2.f))
							.ButtonStyle(&ExpandableButtonStyle)
							.OnClicked(this, &SLoreSourceControlConflictResolutionListRow::OnClickedTheirs)
							.ToolTipText(LOCTEXT("ToolTip_Theirs", "Keep incoming version (just merged or synced)."))
							[
								SNew(SBorder)
								.Padding(4.f)
								.BorderImage(FAppStyle::GetBrush("WhiteBrush"))
								.BorderBackgroundColor(this, &SLoreSourceControlConflictResolutionListRow::GetTheirsBackgroundColorExpanded)
								[
									SNew(SThumbnailLarge)
									.UserId(NormalizeUserId(Item->Theirs.UserId))
									.UserName(Item->Theirs.UserName)
									.AssetClass(Item->Theirs.AssetClass)
									.AssetColor(GetTheirsAssetColor())
									.ThumbnailPath(Item->Theirs.ThumbFileName)
									.DateModified(Item->Theirs.DateModified)
									.IsYou(false)
									.IsDeleted(Item->Theirs.bDeleted)
									.IsLoaded(this, &SLoreSourceControlConflictResolutionListRow::IsLoadedTheirs)
									.IsChecked(this, &SLoreSourceControlConflictResolutionListRow::IsCheckedTheirsCheckBoxState)
									.IsEnabledDiff(this, &SLoreSourceControlConflictResolutionListRow::IsEnabledTheirsDiff)
									.IsEnabledFocusViewport(this, &SLoreSourceControlConflictResolutionListRow::IsEnabledTheirsFocusViewport)
									.IsEnabledFocusContentBrowser(this, &SLoreSourceControlConflictResolutionListRow::IsEnabledTheirsFocusContentBrowser)
									.IsEnabledFocusReferenceViewer(this, &SLoreSourceControlConflictResolutionListRow::IsEnabledTheirsFocusReferenceViewer)
									.IsVisibleDiff(this, &SLoreSourceControlConflictResolutionListRow::IsCheckedTheirsCheckBoxState)
									.IsVisibleFocusViewport(this, &SLoreSourceControlConflictResolutionListRow::IsCheckedTheirsCheckBoxState)
									.IsVisibleFocusContentBrowser(this, &SLoreSourceControlConflictResolutionListRow::IsCheckedTheirsCheckBoxState)
									.IsVisibleFocusReferenceViewer(this, &SLoreSourceControlConflictResolutionListRow::IsCheckedTheirsCheckBoxState)
									.OnClickedDiff(this, &SLoreSourceControlConflictResolutionListRow::OnClickedDiff)
									.OnClickedFocusViewport(this, &SLoreSourceControlConflictResolutionListRow::OnClickedFocusViewport)
									.OnClickedFocusContentBrowser(this, &SLoreSourceControlConflictResolutionListRow::OnClickedFocusContentBrowser)
									.OnClickedFocusReferenceViewer(this, &SLoreSourceControlConflictResolutionListRow::OnClickedFocusReferenceViewer)
									.OnCheckStateChanged(this, &SLoreSourceControlConflictResolutionListRow::OnTheirsCheckBoxStateChanged)
								]
							]
						]
					]
				]
				+ SVerticalBox::Slot()
				.AutoHeight()
				.Padding(0.f, 0.f, 0.f, 2.f)
				[
					SAssignNew(SummaryArea, SExpandableArea)
					.Visibility_Lambda([this]() { return SummaryData.IsEmpty() ? EVisibility::Collapsed : EVisibility::Visible; })
					.InitiallyCollapsed(true)
					.AllowAnimatedTransition(false)
					.OnAreaExpansionChanged(this, &SLoreSourceControlConflictResolutionListRow::OnAreaExpansionChanged)
					.HeaderContent()
					[
						SNew(SHorizontalBox)
						+ SHorizontalBox::Slot()
						.FillWidth(0.33f)
						[
							SNew(SBox)
							.HeightOverride(SLoreSourceControlConflictResolutionWidgetDefs::Property_ItemHeight)
							.VAlign(VAlign_Center)
							[
								SNew(STextBlock)
								.Text(LOCTEXT("ExpandableArea_Summary", "Summary"))
								.Font(FCoreStyle::GetDefaultFontStyle("Bold", 8))
							]
						]
						+ SHorizontalBox::Slot()
						.FillWidth(0.33f)
						[
							SNew(SBox)
							.HeightOverride(SLoreSourceControlConflictResolutionWidgetDefs::Property_ItemHeight)
							.VAlign(VAlign_Center)
							[
								SNew(STextBlock)
								.Text(FText::FromString(FString::Printf(TEXT("(%s) %s"), *LOCTEXT("You", "You").ToString(), *Item->Mine.UserName)))
								.Font(FCoreStyle::GetDefaultFontStyle("Bold", 8))
							]
						]
						+ SHorizontalBox::Slot()
						.FillWidth(0.33f)
						[
							SNew(SBox)
							.HeightOverride(SLoreSourceControlConflictResolutionWidgetDefs::Property_ItemHeight)
							.VAlign(VAlign_Center)
							[
								SNew(STextBlock)
								.Text(FText::FromString(Item->Theirs.UserName))
								.Font(FCoreStyle::GetDefaultFontStyle("Bold", 8))
							]
						]
					]
					.BodyContent()
					[
						SNew(SBox)
						.Padding(0.f, 0.f, 0.f, 0.f)
						[
							SNew(SListView<TSharedPtr<FKeyMineTheirs>>)
							.ListItemsSource(&SummaryData)
							.OnGenerateRow(this, &SLoreSourceControlConflictResolutionListRow::GenerateRowForSummaryList)
							.SelectionMode(ESelectionMode::None)
							.ScrollbarVisibility(EVisibility::Collapsed)
							.HeaderRow(SNew(SHeaderRow)
								.Visibility(EVisibility::Collapsed)
								+ SHeaderRow::Column(SLoreSourceControlConflictResolutionWidgetDefs::ColumnID_Key)
								.DefaultLabel(FText())
								.FillWidth(0.33f)
								+ SHeaderRow::Column(SLoreSourceControlConflictResolutionWidgetDefs::ColumnID_Mine)
								.DefaultLabel(FText::FromString(Item->Mine.UserName))
								.FillWidth(0.33f)
								+ SHeaderRow::Column(SLoreSourceControlConflictResolutionWidgetDefs::ColumnID_Theirs)
								.DefaultLabel(FText::FromString(Item->Theirs.UserName))
								.FillWidth(0.33f)
							)
						]
					]
				]
				+ SVerticalBox::Slot()
				.AutoHeight()
				.Padding(0.f, 0.f, 0.f, 2.f)
				[
					SAssignNew(ModifiedArea, SExpandableArea)
					.Visibility(EVisibility::Collapsed)
					.InitiallyCollapsed(true)
					.Style(&ExpandableAreaStyle)
					.HeaderContent()
					[
						SNew(SHorizontalBox)
						+ SHorizontalBox::Slot()
						.FillWidth(1.f)
						.Padding(16.f, 0.f, 0.f, 0.f)
						[
							SNew(SBox)
							.HeightOverride(SLoreSourceControlConflictResolutionWidgetDefs::Property_ItemHeight)
							.VAlign(VAlign_Center)
							[
								SNew(STextBlock)
								.Text(LOCTEXT("ExpandableArea_Modified", "Modified"))
								.Font(FCoreStyle::GetDefaultFontStyle("Bold", 8))
							]
						]
					]
					.BodyContent()
					[
						SNew(SBox)
						.Padding(0.f, 0.f, 0.f, 0.f)
						[
							SNew(SListView<TSharedPtr<FKeyMineTheirs>>)
							.ListItemsSource(&ModifiedData)
							.OnGenerateRow(this, &SLoreSourceControlConflictResolutionListRow::GenerateRowForModifiedList)
							.SelectionMode(ESelectionMode::None)
							.ScrollbarVisibility(EVisibility::Collapsed)
							.HeaderRow(SNew(SHeaderRow)
								.Visibility(EVisibility::Collapsed)
								+ SHeaderRow::Column(SLoreSourceControlConflictResolutionWidgetDefs::ColumnID_Key)
								.DefaultLabel(FText())
								.FillWidth(0.33f)
								+ SHeaderRow::Column(SLoreSourceControlConflictResolutionWidgetDefs::ColumnID_Mine)
								.DefaultLabel(FText::FromString(Item->Mine.UserName))
								.FillWidth(0.33f)
								+ SHeaderRow::Column(SLoreSourceControlConflictResolutionWidgetDefs::ColumnID_Theirs)
								.DefaultLabel(FText::FromString(Item->Theirs.UserName))
								.FillWidth(0.33f)
							)
						]
					]
				]
			];
	}

	/** Overridden from SMultiColumnTableRow.  Generates a widget for this column of the list row. */
	virtual TSharedRef<SWidget> GenerateWidgetForColumn(const FName& ColumnName) 
	{
		const auto NormalizeUserId = [](const FString& UserId)
		{
			return UserId.Replace(TEXT("-"), TEXT(""));
		};

		TSharedPtr<SWidget> ItemContentWidget;
		if (ColumnName == SLoreSourceControlConflictResolutionWidgetDefs::ColumnID_ExpandLabel)
		{
			ItemContentWidget = SNew(SHorizontalBox)
				+ SHorizontalBox::Slot()
				.AutoWidth()
				.VAlign(VAlign_Center)
				[
					SNew(SVerticalBox)
					+ SVerticalBox::Slot()
					.AutoHeight()
					[
						SNew(SExpanderArrow, SharedThis(this))
						.ToolTipText(LOCTEXT("Button_Expand_ToolTip", "Expand conflict information."))
						.StyleSet(&FCoreStyle::Get())
						.ShouldDrawWires(false)
						.Visibility_Lambda([this]() { return IsVisibleExpanderArrow() ? EVisibility::Visible : EVisibility::Collapsed; })
					]
				]
				+ SHorizontalBox::Slot()
				.AutoWidth()
				.VAlign(VAlign_Center)
				[
					SNew(SVerticalBox)
					+ SVerticalBox::Slot()
					.AutoHeight()
					[
						SNew(SBox)
						.Padding(4.f, 2.f, 0.f, 2.f)
						.Visibility(GetAssetImage() != nullptr ? EVisibility::Visible : EVisibility::Collapsed)
						.WidthOverride(16.f)
						.HeightOverride(16.f)
						[
							SNew(SImage)
							.Image(GetAssetImage())
							.ToolTipText(GetAssetToolTipText())
						]
					]
				];
		}
		else if (ColumnName == SLoreSourceControlConflictResolutionWidgetDefs::ColumnID_AssetLabel)
		{
			ItemContentWidget = SNew(SHorizontalBox)
				+ SHorizontalBox::Slot()
				.AutoWidth()
				.VAlign(VAlign_Center)
				[
					SNew(SHorizontalBox)
					+ SHorizontalBox::Slot()
					.VAlign(VAlign_Center)
					.Padding(4.f, 2.f, 0.f, 2.f)
					[
						SNew(STextBlock)
						.Text(GetAssetNameText())
						.ToolTipText(FText::FromString(Item->FileName))
					]
				];
		}
		else if (ColumnName == SLoreSourceControlConflictResolutionWidgetDefs::ColumnID_MineTheirsLabel)
		{
			if (Item->bMergeable)
			{
				// When mergeable, show VS Code functionality.
				ItemContentWidget = SNew(SHorizontalBox)
					+ SHorizontalBox::Slot()
					.AutoWidth()
					.VAlign(VAlign_Center)
					.HAlign(HAlign_Right)
					.Padding(4.f, 2.f)
					[
						SNew(SButton)
						.ButtonStyle(&VSCodeButtonStyle)
						.OnClicked(this, &SLoreSourceControlConflictResolutionListRow::OnClickedVSCode)
						.Content()
						[
							SNew(SHorizontalBox)
							.ToolTipText(this, &SLoreSourceControlConflictResolutionListRow::GetMergeableToolTip)
							+ SHorizontalBox::Slot()
							.AutoWidth()
							.VAlign(VAlign_Center)
							[
								SNew(SVerticalBox)
								+ SVerticalBox::Slot()
								.AutoHeight()
								[
									SNew(SImage)
									.Image(this, &SLoreSourceControlConflictResolutionListRow::GetMergeableImage)
								]
							]
							+ SHorizontalBox::Slot()
							.VAlign(VAlign_Center)
							.Padding(4.f, 2.f, 4.f, 2.f)
							[
								SNew(STextBlock)
								.Text(this, &SLoreSourceControlConflictResolutionListRow::GetMergeableText)
							]
						]
					];
			}
			else
			{
				static FSlateRoundedBoxBrush ButtonBrush(FStyleColors::White, 4.f);

				// When NOT mergeable, show 'Mine' / 'Theirs' buttons.
				ItemContentWidget = SNew(SHorizontalBox)
					+ SHorizontalBox::Slot()
					.FillWidth(1.f)
					.HAlign(HAlign_Center)
					[
						SNew(SHorizontalBox)
						+ SHorizontalBox::Slot()
						.AutoWidth()
						.Padding(2.f)
						[
							SAssignNew(MineButton, SButton)
							.ContentPadding(0.f)
							.ButtonStyle(&FAppStyle::Get().GetWidgetStyle<FButtonStyle>("SimpleButton"))
							.OnClicked(this, &SLoreSourceControlConflictResolutionListRow::OnClickedMine)
							.ToolTipText(LOCTEXT("ToolTip_Mine", "Keep current version."))
							.Visibility_Lambda([this]() { return IsItemExpanded() ? EVisibility::Collapsed : EVisibility::Visible; })
							[
								SNew(SBorder)
								.BorderImage(&ButtonBrush)
								.BorderBackgroundColor(this, &SLoreSourceControlConflictResolutionListRow::GetMineBackgroundColorSparse)
								.Padding(4.f, 2.f)
								[
									SNew(SHorizontalBox)
									+ SHorizontalBox::Slot()
									.AutoWidth()
									.HAlign(HAlign_Center)
									.VAlign(VAlign_Top)
									.Padding(0.f, 0.f, 2.f, 0.f)
									[
										SNew(SImage)
										.Image(this, &SLoreSourceControlConflictResolutionListRow::GetMineCheckBoxImage)
									]
									+ SHorizontalBox::Slot()
									.AutoWidth()
									.VAlign(VAlign_Center)
									[
										SNew(SThumbnailSmall)
										.AssetClass(Item->Mine.AssetClass)
										.AssetColor(GetMineAssetColor())
										.ThumbnailPath(Item->Mine.ThumbFileName)
										.IsDeleted(Item->Mine.bDeleted)
										.IsChecked(this, &SLoreSourceControlConflictResolutionListRow::IsCheckedMineCheckBoxState)
									]
								]
							]
						]
						+ SHorizontalBox::Slot()
						.AutoWidth()
						.Padding(2.f)
						[
							SAssignNew(TheirsButton, SButton)
							.ContentPadding(0.f)
							.ButtonStyle(&FAppStyle::Get().GetWidgetStyle<FButtonStyle>("SimpleButton"))
							.OnClicked(this, &SLoreSourceControlConflictResolutionListRow::OnClickedTheirs)
							.ToolTipText(LOCTEXT("ToolTip_Theirs", "Keep incoming version (just merged or synced)."))
							.Visibility_Lambda([this]() { return IsItemExpanded() ? EVisibility::Collapsed : EVisibility::Visible; })
							[
								SNew(SBorder)
								.BorderImage(&ButtonBrush)
								.BorderBackgroundColor(this, &SLoreSourceControlConflictResolutionListRow::GetTheirsBackgroundColorSparse)
								.Padding(4.f, 2.f)
								[
									SNew(SHorizontalBox)
									+ SHorizontalBox::Slot()
									.AutoWidth()
									.HAlign(HAlign_Center)
									.VAlign(VAlign_Fill)
									.Padding(0.f, 0.f, 2.f, 0.f)
									[
										SNew(SVerticalBox)
										+ SVerticalBox::Slot()
										.AutoHeight()
										.VAlign(VAlign_Top)
										[
											SNew(SImage)
											.Image(this, &SLoreSourceControlConflictResolutionListRow::GetTheirsCheckBoxImage)
										]
										+ SVerticalBox::Slot()
										.VAlign(VAlign_Bottom)
										.Padding(0.f, 0.f, 0.f, 2.f)
										[
											SNew(SAvatar)
											.Identifier(NormalizeUserId(Item->Theirs.UserId))
											.Description(Item->Theirs.UserName)
											.ToolTipText(FText::FromString(Item->Theirs.UserName))
										]
									]
									+ SHorizontalBox::Slot()
									.AutoWidth()
									.VAlign(VAlign_Center)
									[
										SNew(SThumbnailSmall)
										.AssetClass(Item->Theirs.AssetClass)
										.AssetColor(GetTheirsAssetColor())
										.ThumbnailPath(Item->Theirs.ThumbFileName)
										.IsDeleted(Item->Theirs.bDeleted)
										.IsChecked(this, &SLoreSourceControlConflictResolutionListRow::IsCheckedTheirsCheckBoxState)
									]
								]
							]
						]
					];
			}
		}

		return ItemContentWidget.ToSharedRef();
	}

	TSharedRef<ITableRow> GenerateRowForSummaryList(TSharedPtr<FKeyMineTheirs> InItem, const TSharedRef<STableViewBase>& OwnerTable)
	{
		TSharedRef<ITableRow> Row =
			SNew(SLoreSourceControlConflictResolutionPropertyListRow, OwnerTable)
			.Item(InItem);

		return Row;
	}

	TSharedRef<ITableRow> GenerateRowForModifiedList(TSharedPtr<FKeyMineTheirs> InItem, const TSharedRef<STableViewBase>& OwnerTable)
	{
		TSharedRef<ITableRow> Row =
			SNew(SLoreSourceControlConflictResolutionPropertyListRow, OwnerTable)
			.Item(InItem);

		return Row;
	}

	virtual void ToggleExpansion() override
	{
		if (!Item->bMergeable)
		{
			bExpanded = !bExpanded;
		}

		if (TSharedPtr<STableViewBase> ListView = ListWidget.Pin())
		{
			ListView->RequestListRefresh();
		}
	}

	virtual bool IsItemExpanded() const override
	{
		return bExpanded;
	}

	virtual int32 DoesItemHaveChildren() const
	{
		return 1; /* Simulate children to ensure the SExpanderArrow becomes visible */
	}

public:
	bool IsLoadedMine() const
	{
		return Item->ResolveState == EConflictResolveState::Mine || Item->ResolveState == EConflictResolveState::None;
	}
	
	bool IsLoadedTheirs() const
	{
		return Item->ResolveState == EConflictResolveState::Theirs;
	}

	bool IsCheckedMineCheckBoxState() const
	{
		return ResolveState.Get() == EConflictResolveState::Mine;
	}

	bool IsCheckedTheirsCheckBoxState() const
	{
		return ResolveState.Get() == EConflictResolveState::Theirs;
	}

	bool IsEnabledMineDiff() const
	{
		return IsCheckedMineCheckBoxState() && Controller->IsDiffable(Item->FileName) && !Item->Mine.bDeleted && !Item->Theirs.bDeleted;
	}

	bool IsEnabledMineFocusViewport() const
	{
		return IsCheckedMineCheckBoxState() && Controller->IsFocusableInViewport(Item->FileName) && !Item->Mine.bDeleted;
	}
	
	bool IsEnabledMineFocusContentBrowser() const
	{
		return IsCheckedMineCheckBoxState() && Controller->IsFocusableInContentBrowser(Item->FileName) && !Item->Mine.bDeleted;
	}
	
	bool IsEnabledMineFocusReferenceViewer() const
	{
		return IsCheckedMineCheckBoxState() && Controller->IsFocusableInReferenceViewer(Item->FileName) && !Item->Mine.bDeleted;
	}

	bool IsEnabledTheirsDiff() const
	{
		return IsCheckedTheirsCheckBoxState() && Controller->IsDiffable(Item->FileName) && !Item->Theirs.bDeleted && !Item->Mine.bDeleted;
	}
	
	bool IsEnabledTheirsFocusViewport() const
	{
		return IsCheckedTheirsCheckBoxState() && Controller->IsFocusableInViewport(Item->FileName) && !Item->Theirs.bDeleted;
	}

	bool IsEnabledTheirsFocusContentBrowser() const
	{
		return IsCheckedTheirsCheckBoxState() && Controller->IsFocusableInContentBrowser(Item->FileName) && !Item->Theirs.bDeleted;
	}

	bool IsEnabledTheirsFocusReferenceViewer() const
	{
		return IsCheckedTheirsCheckBoxState() && Controller->IsFocusableInReferenceViewer(Item->FileName) && !Item->Theirs.bDeleted;
	}

	bool IsVisibleExpanderArrow() const
	{
		return !Item->bMergeable;
	}

	bool IsVisibleCheckMark() const
	{
		if (Item->bMergeable)
		{
			return ResolveState.Get() == EConflictResolveState::Merge || ResolveState.Get() == EConflictResolveState::AutoMerge;
		}
		else
		{
			return IsCheckedMineCheckBoxState() || IsCheckedTheirsCheckBoxState();
		}
	}

	bool IsResolved() const
	{
		return (ResolveState.Get() != EConflictResolveState::None);
	}

	void OnMineCheckBoxStateChanged(ECheckBoxState InCheckBoxState)
	{
		if (InCheckBoxState == ECheckBoxState::Checked)
		{
			BroadcastResolveState(EConflictResolveState::Mine);
		}
		else if (IsCheckedMineCheckBoxState())
		{
			BroadcastResolveState(EConflictResolveState::None);
		}
	}

	void OnTheirsCheckBoxStateChanged(ECheckBoxState InCheckBoxState)
	{
		if (InCheckBoxState == ECheckBoxState::Checked)
		{
			BroadcastResolveState(EConflictResolveState::Theirs);
		}
		else if (IsCheckedTheirsCheckBoxState())
		{
			BroadcastResolveState(EConflictResolveState::None);
		}
	}

	void OnAreaExpansionChanged(bool bIsExpanded)
	{
		ModifiedArea->SetExpanded(bIsExpanded);
		ModifiedArea->SetVisibility(bIsExpanded && !ModifiedData.IsEmpty() ? EVisibility::Visible : EVisibility::Collapsed);
	}

	FReply OnClickedMine()
	{
		OnMineCheckBoxStateChanged(ECheckBoxState::Checked);
		return FReply::Handled();
	}

	FReply OnClickedTheirs()
	{
		OnTheirsCheckBoxStateChanged(ECheckBoxState::Checked);
		return FReply::Handled();
	}

	FReply OnClickedDiff()
	{
		OnDiff.ExecuteIfBound(Item);
		return FReply::Handled();
	}

	FReply OnClickedFocusViewport()
	{
		OnFocusViewport.ExecuteIfBound(Item);
		return FReply::Handled();
	}

	FReply OnClickedFocusContentBrowser()
	{
		OnFocusContentBrowser.ExecuteIfBound(Item);
		return FReply::Handled();
	}

	FReply OnClickedFocusReferenceViewer()
	{
		OnFocusReferenceViewer.ExecuteIfBound(Item);
		return FReply::Handled();
	}

	FReply OnClickedVSCode()
	{
		if (Item->bMergeable)
		{
			if (ResolveState.Get() == EConflictResolveState::Merge)
			{
				Controller->FocusVisualStudioCode(Item->FileName);
				return FReply::Handled();
			}
			if (ResolveState.Get() == EConflictResolveState::AutoMerge)
			{
				Controller->FocusVisualStudioCode(Item->FileName);
				return FReply::Handled();
			}

			Controller->MergeVisualStudioCode(Item->FileName);
			return FReply::Handled();
		}

		return FReply::Handled();
	}

	FSlateColor GetMineAssetColor() const
	{
		return Item->Mine.bDeleted ? FLinearColor::Transparent : Item->Mine.AssetColor;
	}

	FSlateColor GetTheirsAssetColor() const
	{
		return Item->Theirs.bDeleted ? FLinearColor::Transparent : Item->Theirs.AssetColor;
	}
	
	FSlateColor GetMineBackgroundColorSparse() const
	{
		return IsCheckedMineCheckBoxState() ? FLinearColor::FromSRGBColor(FColor::FromHex("#263443")) : FStyleColors::Transparent;
	}

	FSlateColor GetTheirsBackgroundColorSparse() const
	{
		return IsCheckedTheirsCheckBoxState() ? FLinearColor::FromSRGBColor(FColor::FromHex("#263443")) : FStyleColors::Transparent;
	}

	FSlateColor GetMineBackgroundColorExpanded() const
	{
		return IsCheckedMineCheckBoxState() ? FLinearColor::FromSRGBColor(FColor::FromHex("#263443")) : FStyleColors::Panel;
	}

	FSlateColor GetTheirsBackgroundColorExpanded() const
	{
		return IsCheckedTheirsCheckBoxState() ? FLinearColor::FromSRGBColor(FColor::FromHex("#263443")) : FStyleColors::Panel;
	}

	FText GetMergeableText() const
	{
		if (Item->bMergeable)
		{
			if (ResolveState.Get() == EConflictResolveState::Merge)
			{
				return LOCTEXT("Mergeable_Resolved", "Resolved");
			}
			if (ResolveState.Get() == EConflictResolveState::AutoMerge)
			{
				return LOCTEXT("Mergeable_AutoResolved", "Auto-resolved");
			}

			return LOCTEXT("Mergeable_ResolveVSCode", "Resolve in VS Code");
		}

		return FText::GetEmpty();
	}

	FText GetMergeableToolTip() const
	{
		if (Item->bMergeable)
		{
			if (ResolveState.Get() == EConflictResolveState::Merge)
			{
				return LOCTEXT("Mergeable_Resolved_ToolTip", "You have already resolved this conflict. Click here to review in your source code editor.");
			}
			if (ResolveState.Get() == EConflictResolveState::AutoMerge)
			{
				return LOCTEXT("Mergeable_AutoResolved_ToolTip", "This conflict has been automatically resolved. Click here to review in your source code editor.");
			}

			return LOCTEXT("Mergeable_ResolveVSCode_ToolTip", "You have to resolve this conflict. Click here to do so using your source code editor.");
		}

		return FText::GetEmpty();
	}

	FText GetAssetNameText() const
	{
		FString AssetName = Item->GetAssetName();
		if (!AssetName.IsEmpty())
		{
			return FText::FromString(AssetName);
		}

		const FSlateBrush* AssetImage = GetAssetImage();
		if (AssetImage != nullptr)
		{
			// Extension not needed as we display an asset icon.
			return FText::FromString(FPaths::GetBaseFilename(Item->FileName));
		}
		else
		{
			return FText::FromString(FPaths::GetCleanFilename(Item->FileName));
		}
	}

	FText GetAssetToolTipText() const
	{
		const FString Extension = FPaths::GetExtension(Item->FileName);
		if (Extension == TEXT("verse"))
		{
			return LOCTEXT("Verse", "Verse");
		}
		return FText::GetEmpty();
	}

	const FSlateBrush* GetAssetImage() const
	{
		const FString Extension = FPaths::GetExtension(Item->FileName);
		if (Extension == TEXT("verse"))
		{
			return GetVerseImage();
		}
		return nullptr;
	}

	const FSlateBrush* GetVerseImage() const
	{
		return FAppStyle::Get().GetBrush("Icons.C++");
	}

	const FSlateBrush* GetMergeableImage() const
	{
		if (Item->bMergeable)
		{
			if (ResolveState.Get() == EConflictResolveState::Merge)
			{
				return FAppStyle::Get().GetBrush("Icons.Check");
			}
			if (ResolveState.Get() == EConflictResolveState::AutoMerge)
			{
				return FAppStyle::Get().GetBrush("Icons.Check");
			}
		}

		return nullptr;
	}

	const FSlateBrush* GetOpenExternalImage() const
	{
		if (const ISlateStyle* RevisionControlStyle = FSlateStyleRegistry::FindSlateStyle("DefaultRevisionControlStyle"))
		{
			return RevisionControlStyle->GetBrush("RevisionControl.ConflictResolution.OpenExternal");
		}
		return FAppStyle::Get().GetBrush("Icons.CircleArrowUp");
	}

	const FSlateBrush* GetMineCheckBoxImage() const
	{
		const FCheckBoxStyle& AppStyle_RadioButton = FAppStyle::GetWidgetStyle<FCheckBoxStyle>("RadioButton");

		bool bChecked = IsCheckedMineCheckBoxState();
		bool bPressed = MineButton->IsPressed();
		bool bHovered = MineButton->IsHovered();

		if (bChecked)
		{
			if (bPressed)
			{
				return &AppStyle_RadioButton.CheckedPressedImage;
			}
			if (bHovered)
			{
				return &AppStyle_RadioButton.CheckedHoveredImage;
			}
			return &AppStyle_RadioButton.CheckedImage;
		}
		else
		{
			if (bPressed)
			{
				return &AppStyle_RadioButton.UncheckedPressedImage;
			}
			if (bHovered)
			{
				return &AppStyle_RadioButton.UncheckedHoveredImage;
			}
			return &AppStyle_RadioButton.UncheckedImage;
		}
	}

	const FSlateBrush* GetTheirsCheckBoxImage() const
	{
		const FCheckBoxStyle& AppStyle_RadioButton = FAppStyle::GetWidgetStyle<FCheckBoxStyle>("RadioButton");

		bool bChecked = IsCheckedTheirsCheckBoxState();
		bool bPressed = TheirsButton->IsPressed();
		bool bHovered = TheirsButton->IsHovered();

		if (bChecked)
		{
			if (bPressed)
			{
				return &AppStyle_RadioButton.CheckedPressedImage;
			}
			if (bHovered)
			{
				return &AppStyle_RadioButton.CheckedHoveredImage;
			}
			return &AppStyle_RadioButton.CheckedImage;
		}
		else
		{
			if (bPressed)
			{
				return &AppStyle_RadioButton.UncheckedPressedImage;
			}
			if (bHovered)
			{
				return &AppStyle_RadioButton.UncheckedHoveredImage;
			}
			return &AppStyle_RadioButton.UncheckedImage;
		}
	}

private:
	void BroadcastResolveState(EConflictResolveState InResolveState)
	{
		OnResolveStateChanged.ExecuteIfBound(Item, InResolveState);
	}

private:

	/** Weak reference to the SLoreSourceControlConflictWarningWidget that owns our list. */
	TWeakPtr<SLoreSourceControlConflictResolutionWidget> ConflictWidget;

	/** The list widget that owns the row */
	TWeakPtr<STableViewBase> ListWidget;

	/** The controller that drives the widget. */
	TSharedPtr<ILoreSourceControlConflictResolutionController> Controller;

	/** The item associated with this row. */
	TSharedPtr<FLoreSourceControlConflictData> Item;

	/** The handler to call if any resolve state changes. */
	FOnResolveStateChanged OnResolveStateChanged;

	/** The handler to call on any item actions. */
	FOnItemAction OnDiff;
	FOnItemAction OnFocusViewport;
	FOnItemAction OnFocusContentBrowser;
	FOnItemAction OnFocusReferenceViewer;

	/** The widgets associated with this row. */
	TSharedPtr<SHorizontalBox> SparseRow;
	TSharedPtr<SHorizontalBox> ExpandedRow;

	/** The widgets associated with the expandable area's. */
	TSharedPtr<SExpandableArea> SummaryArea;
	TSharedPtr<SExpandableArea> ModifiedArea;

	/** The 'mine' button */
	TSharedPtr<SButton> MineButton;

	/** The 'theirs' button */
	TSharedPtr<SButton> TheirsButton;

	/** The 'summary' data */
	TArray<TSharedPtr<FKeyMineTheirs>> SummaryData;

	/** The 'modified' data */
	TArray<TSharedPtr<FKeyMineTheirs>> ModifiedData;

	/** The ResolveState */
	TAttribute<EConflictResolveState> ResolveState;

	/** Styles */
	FButtonStyle ExpandableButtonStyle;
	FButtonStyle VSCodeButtonStyle;
	FExpandableAreaStyle ExpandableAreaStyle;

	/** State booleans */
	bool bExpanded = false;
};

/** Widget: ConflictResolution */
class SLoreSourceControlConflictResolutionWidget
	: public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SLoreSourceControlConflictResolutionWidget) { }

		SLATE_ARGUMENT(TSharedPtr<SWindow>, Window);
		SLATE_ARGUMENT(TSharedPtr<ILoreSourceControlConflictResolutionController>, Controller);

	SLATE_END_ARGS()

public:
	/**
	 * Constructs the widget.
	 *
	 * @param InArgs - Construction arguments.
	 */
	void Construct(const FArguments& InArgs)
	{
		bPendingRefresh = false;
		bPendingConfirm = false;

		Controller = InArgs._Controller;
		ConflictsChangedDelegate = Controller->RegisterSourceControlConflictsChanged(
			FLoreSourceControlConflictsChanged::FDelegate::CreateSP(this, &SLoreSourceControlConflictResolutionWidget::OnSourceControlConflictsChanged)
		);

		ClearButtonStyle = FAppStyle::Get().GetWidgetStyle<FButtonStyle>("Button");
		ClearButtonStyle.SetNormalPadding(FMargin(3.f, 3.f, 3.f, 3.f));
		ClearButtonStyle.SetPressedPadding(FMargin(3.f, 4.f, 3.f, 2.f));

		ChildSlot
		[
			SNew(SVerticalBox)
			+ SVerticalBox::Slot()
			.Padding(0.f)
			[
				MakeConflictsView()
			]
			+ SVerticalBox::Slot()
			.Padding(0.f)
			[
				MakeConflictsUpcomingView()
			]
			+ SVerticalBox::Slot()
			.Padding(0.f)
			[
				MakeNoConflictsView()
			]
			+ SVerticalBox::Slot()
			.Padding(0.f)
			[
				MakeNoRevisionControlView()
			]
			+ SVerticalBox::Slot()
			.Padding(0.f)
			[
				MakeThrobberView()
			]
		];

		RequestConflicts();
	}

	/** Destructor */
	virtual ~SLoreSourceControlConflictResolutionWidget()
	{
		if (!IsEngineExitRequested())
		{
			Controller->UnregisterSourceControlConflictsChanged(ConflictsChangedDelegate);
			ConflictsChangedDelegate.Reset();
		}
	}

private:
	/** Constructs the conflicts view, visible when there are unresolved conflicts */
	TSharedRef<SWidget> MakeConflictsView()
	{
		return SNew(SVerticalBox)
			.Visibility(this, &SLoreSourceControlConflictResolutionWidget::GetConflictsViewVisibility)
			+ SVerticalBox::Slot()
			.AutoHeight()
			.HAlign(HAlign_Fill)
			.VAlign(VAlign_Center)
			.Padding(4.f, 0.f)
			[
				MakeHeaderBar()
			]
			+ SVerticalBox::Slot()
			.FillHeight(1.f)
			.HAlign(HAlign_Fill)
			.VAlign(VAlign_Top)
			.Padding(4.f, 0.f)
			[
				MakeContentPanel()
			]
			+ SVerticalBox::Slot()
			.AutoHeight()
			.HAlign(HAlign_Fill)
			.VAlign(VAlign_Center)
			.Padding(4.f, 0.f)
			[
				MakeFooterBar()
			];
	}

	/** Constructs the conflicts upcoming view, visible when there are upcoming conflicts */
	TSharedRef<SWidget> MakeConflictsUpcomingView()
	{
		return SNew(SVerticalBox)
			.Visibility(this, &SLoreSourceControlConflictResolutionWidget::GetConflictsUpcomingViewVisibility)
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
					SNew(SVerticalBox)
					+ SVerticalBox::Slot()
					.HAlign(HAlign_Center)
					.Padding(4.f, 4.f)
					[
						SNew(SImage)
						.Image(FAppStyle::Get().GetBrush("Icons.WarningWithColor.Large"))
					]
					+ SVerticalBox::Slot()
					.HAlign(HAlign_Center)
					.VAlign(VAlign_Center)
					.Padding(4.f, 4.f)
					.AutoHeight()
					[
						SNew(STextBlock)
						.Text(LOCTEXT("ConflictsUpcoming", "Some of your local changes conflict with later revisions on the project. Sync Latest or Check In Changes to review and address these issues."))
						.WrapTextAt(300.f)
					]
				]
			];
	}

	/** Constructs the empty view, visible when there are no conflicts */
	TSharedRef<SWidget> MakeNoConflictsView()
	{
		return SNew(SVerticalBox)
			.Visibility(this, &SLoreSourceControlConflictResolutionWidget::GetNoConflictsViewVisibility)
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
					SNew(STextBlock)
					.Text(LOCTEXT("NoConflicts", "Well done! There are no conflicts!"))
				]
			];
	}

	/** Constructs the empty view, visible when there is no revision control */
	TSharedRef<SWidget> MakeNoRevisionControlView()
	{
		return SNew(SVerticalBox)
			.Visibility(this, &SLoreSourceControlConflictResolutionWidget::GetNoRevisionControlViewVisibility)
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
					SNew(STextBlock)
					.Text(LOCTEXT("NoRevisionControl", "Connect to Lore."))
				]
			];
	}

	/** Constructs the throbber view, when an operation is busy */
	TSharedRef<SWidget> MakeThrobberView()
	{
		return SNew(SVerticalBox)
			.Visibility(this, &SLoreSourceControlConflictResolutionWidget::GetThrobberViewVisibility)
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

	/** Constructs the header bar of the conflicts view */
	TSharedRef<SWidget> MakeHeaderBar()
	{
	#if WITH_EDITOR
		const FSlateBrush* Icon = FAppStyle::Get().GetBrush("MaterialEditor.CameraHome");
	#else
		const FSlateBrush* Icon = FAppStyle::Get().GetBrush("Icons.cylinder");
	#endif

		return SNew(SHorizontalBox)
			+ SHorizontalBox::Slot()
			.Padding(4.f, 4.f)
			[
				SNew(STextBlock)
				.Text(this, &SLoreSourceControlConflictResolutionWidget::GetHeaderBarText)
				.Margin(4.f)
			]
			+ SHorizontalBox::Slot()
			.AutoWidth()
			.HAlign(HAlign_Right)
			.VAlign(VAlign_Center)
			[
				SNew(SVerticalBox)
				+ SVerticalBox::Slot()
				.AutoHeight()
				[
					SNew(SHorizontalBox)
					+ SHorizontalBox::Slot()
					.AutoWidth()
					.VAlign(VAlign_Center)
					[
						SNew(SButton)
						.Text(LOCTEXT("Header_AllMine", "All Current"))
						.ToolTipText_Lambda([this]() {
							uint64 RevisionNumberTheirs = (Items.Num() > 0) ? Items[0]->Theirs.RevisionSequence : 0;
							if (RevisionNumberTheirs > 0)
							{
								const FString BranchName = Items[0]->Theirs.RevisionBranchName;
								return FText::Format(
									LOCTEXT("Header_AllMine_ToolTip", "The changes in revision {0} on '{1}' will be ignored in favor of your local conflicting changes."),
									{ RevisionNumberTheirs, FText::FromString(BranchName)}
								);
							}
							else
							{
								return FText::GetEmpty();
							}
						})
						.OnClicked(this, &SLoreSourceControlConflictResolutionWidget::OnClickedAllMine)
						.IsEnabled(this, &SLoreSourceControlConflictResolutionWidget::IsEnabledAllMine)
					]
					+ SHorizontalBox::Slot()
					.AutoWidth()
					.VAlign(VAlign_Center)
					.Padding(4.f, 0.f)
					[
						SNew(SButton)
							.Text(LOCTEXT("Header_AllTheirs", "All Incoming"))
							.ToolTipText_Lambda([this]() {
								uint64 RevisionNumberTheirs = (Items.Num() > 0) ? Items[0]->Theirs.RevisionSequence : 0;
								if (RevisionNumberTheirs > 0)
								{
									const FString BranchName = Items[0]->Theirs.RevisionBranchName;
									return FText::Format(
										LOCTEXT("Header_AllTheirs_ToolTip", "The changes in revision {0} on '{1}' will overwrite your local conflicting changes."),
										{ RevisionNumberTheirs, FText::FromString(BranchName) }
									);
								}
								else
								{
									return FText::GetEmpty();
								}
							})
						.OnClicked(this, &SLoreSourceControlConflictResolutionWidget::OnClickedAllTheirs)
						.IsEnabled(this, &SLoreSourceControlConflictResolutionWidget::IsEnabledAllTheirs)
					]
					+ SHorizontalBox::Slot()
					.AutoWidth()
					.Padding(4.f, 0.f)
					[
						SNew(SButton)
						.ButtonStyle(&ClearButtonStyle)
						.OnClicked(this, &SLoreSourceControlConflictResolutionWidget::OnClickedClear)
						.IsEnabled(this, &SLoreSourceControlConflictResolutionWidget::IsEnabledClear)
						.ToolTipText(LOCTEXT("Header_Clear_ToolTip", "Reset your selection(s)."))
						.Content()
						[
							SNew(SImage)
							.Image(GetClearAllImage())
						]
					]
				]
			];
	}

	/** Constructs the list view of the conflicts view */
	TSharedRef<SWidget> MakeContentPanel()
	{
		TSharedPtr<SHeaderRow> ListViewHeaderRow;
		ListViewHeaderRow = SNew(SHeaderRow);
		ListViewHeaderRow->SetVisibility(EVisibility::Collapsed);

		ListViewHeaderRow->AddColumn(
			SHeaderRow::Column(SLoreSourceControlConflictResolutionWidgetDefs::ColumnID_ExpandLabel)
			.DefaultLabel(FText())
			.FixedWidth(14.f)
		);

		ListViewHeaderRow->AddColumn(
			SHeaderRow::Column(SLoreSourceControlConflictResolutionWidgetDefs::ColumnID_AssetLabel)
			.DefaultLabel(LOCTEXT("ColumnLabel_Asset", "Asset"))
			.FillWidth(0.5f)
		);

		ListViewHeaderRow->AddColumn(
			SHeaderRow::Column(SLoreSourceControlConflictResolutionWidgetDefs::ColumnID_MineTheirsLabel)
			.DefaultLabel(LOCTEXT("ColumnLabel_MineTheirs", "Mine / Theirs"))
			.FixedWidth(215)
			.HAlignCell(HAlign_Right)
		);

		return SNew(SVerticalBox)
			+ SVerticalBox::Slot()
			.FillHeight(1.f)
			.Padding(0.f)
			[
				SNew(SBorder)
				.Padding(0.f)
				.Visibility_Lambda([this]() -> EVisibility
				{
					return Items.Num() > 0 ? EVisibility::Visible : EVisibility::Collapsed;
				})
				[
					SNew(SBorder)
					.Padding(0.f)
					[
						SAssignNew(ListView, SExpandableListView<TSharedPtr<FLoreSourceControlConflictData>>)
						.ListItemsSource(&Items)
						.OnGenerateRow(this, &SLoreSourceControlConflictResolutionWidget::OnGenerateRowForList)
						.HeaderRow(ListViewHeaderRow)
						.SelectionMode(ESelectionMode::None)
					]
				]
			];
	}

	/** Constructs the footer of the conflicts view */
	TSharedRef<SWidget> MakeFooterBar()
	{
		return SNew(SBorder)
			.BorderImage(FAppStyle::GetBrush("WhiteBrush"))
			.BorderBackgroundColor(FStyleColors::Panel)
			[
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot()
				.FillWidth(1.0f)
				.HAlign(HAlign_Left)
				.VAlign(VAlign_Center)
				.Padding(4.f)
				[
					SNew(STextBlock)
					.Text(this, &SLoreSourceControlConflictResolutionWidget::GetFooterBarConflictsText)
				]
				+ SHorizontalBox::Slot()
				.AutoWidth()
				.HAlign(HAlign_Right)
				.VAlign(VAlign_Center)
				.Padding(4.f)
				[
					SNew(SPrimaryButton)
					.Text(this, &SLoreSourceControlConflictResolutionWidget::GetReloadLevelText)
					.ToolTipText(this, &SLoreSourceControlConflictResolutionWidget::GetReloadLevelToolTip)
					.OnClicked(this, &SLoreSourceControlConflictResolutionWidget::OnClickedReloadLevel)
					.IsEnabled(this, &SLoreSourceControlConflictResolutionWidget::IsEnabledReloadLevel)
				]
				+ SHorizontalBox::Slot()
				.AutoWidth()
				.HAlign(HAlign_Right)
				.VAlign(VAlign_Center)
				.Padding(4.f)
				[
					SNew(SPrimaryButton)
					.Icon(FCoreStyle::Get().GetBrush("Icons.Check"))
					.Text(this, &SLoreSourceControlConflictResolutionWidget::GetResolveConflictsText)
					.ToolTipText(this, &SLoreSourceControlConflictResolutionWidget::GetResolveConflictsToolTip)
					.OnClicked(this, &SLoreSourceControlConflictResolutionWidget::OnClickedResolveConflicts)
					.IsEnabled(this, &SLoreSourceControlConflictResolutionWidget::IsEnabledResolveConflicts)
				]
			];
	}

public:
	/** Public event handlers */
	void OnResolveStateChanged(const TSharedPtr<FLoreSourceControlConflictData>& InItem, EConflictResolveState InResolveState)
	{
		Selections.Add(InItem->FileName, InResolveState);
	}

	void OnDiff(const TSharedPtr<FLoreSourceControlConflictData>& InItem)
	{
		Controller->Diff(InItem->FileName);
	}

	void OnFocusViewport(const TSharedPtr<FLoreSourceControlConflictData>& InItem)
	{
		ApplySelectionsIfChanged(InItem);

		Controller->FocusViewport(InItem->FileName);
	}

	void OnFocusContentBrowser(const TSharedPtr<FLoreSourceControlConflictData>& InItem)
	{
		ApplySelectionsIfChanged(InItem);

		Controller->FocusContentBrowser(InItem->FileName);
	}

	void OnFocusReferenceViewer(const TSharedPtr<FLoreSourceControlConflictData>& InItem)
	{
		ApplySelectionsIfChanged(InItem);

		Controller->FocusReferenceViewer(InItem->FileName);
	}

private:
	/** Texts */

	FText GetHeaderBarText() const
	{
		const FText& RevisionText = GetRevisionTextTheirsExtended();
		return FText::Format(LOCTEXT("Header_Bar_Text", "Conflicts with {0}"), RevisionText);
	}

	FText GetFooterBarConflictsText() const
	{
		int32 NumRemaining = GetNumRemaining();
		return FText::Format(LOCTEXT("FooterBar_Conflicts", "{0} {0}|plural(one=Conflict,other=Conflicts) Remaining"), NumRemaining);
	}

	FText GetResolveConflictsText() const
	{
		int32 NumConflicted = GetNumConflicted();
		return FText::Format(LOCTEXT("Button_ResolveConflicts", "Resolve {0}|plural(one=Conflict,other=Conflicts)"), NumConflicted);
	}

	FText GetResolveConflictsToolTip() const
	{
		return LOCTEXT("Button_ResolveConflicts_ToolTip", "Conclude conflict resolution using your selected choice(s).");
	}

	FText GetReloadLevelText() const
	{
		return LOCTEXT("Button_ReloadLevel", "Reload level to preview");
	}

	FText GetReloadLevelToolTip() const
	{
		return LOCTEXT("Button_ReloadLevel_ToolTip", "Reloads the level to apply your selection(s) in the viewport.");
	}

	FText GetRevisionTextTheirs() const
	{
		if (Items.Num() > 0)
		{
			uint64 RevisionNumber = Items[0]->Theirs.RevisionSequence;
			if (RevisionNumber != 0)
			{
				return FText::Format(LOCTEXT("Revision_Text", "{0}"), RevisionNumber);
			}
		}
		return FText::FromString(TEXT("?"));
	}

	FText GetRevisionTextTheirsExtended() const
	{
		if (Items.Num() > 0)
		{
			const uint64 RevisionNumber = Items[0]->Theirs.RevisionSequence;
			if (RevisionNumber != 0)
			{
				const FString BranchName = Items[0]->Theirs.RevisionBranchName;
				return FText::Format(LOCTEXT("Revision_Text_Extended", "{0}@{1}"), { FText::FromString(BranchName), RevisionNumber });
			}
		}
		return LOCTEXT("Revision_Text_Extended_Unknown", "Revision ?");
	}

private:
	/** Visibility */

	EVisibility GetConflictsViewVisibility() const
	{
		int32 NumConflicted = GetNumConflicted();
		return (NumConflicted > 0) && !bPendingRefresh && !bPendingConfirm && IsAvailableLoreSourceControl()
			? EVisibility::Visible
			: EVisibility::Collapsed;
	}

	EVisibility GetConflictsUpcomingViewVisibility() const
	{
		int32 NumConflicted = GetNumConflicted();
		int32 NumUpcoming = Controller->GetNumConflictsUpcoming();
		return (NumConflicted <= 0) && (NumUpcoming > 0) && !bPendingRefresh && !bPendingConfirm && IsAvailableLoreSourceControl()
			? EVisibility::Visible
			: EVisibility::Collapsed;
	}

	EVisibility GetNoConflictsViewVisibility() const
	{
		int32 NumConflicted = GetNumConflicted();
		int32 NumUpcoming = Controller->GetNumConflictsUpcoming();
		return (NumConflicted <= 0) && (NumUpcoming <= 0) && !bPendingRefresh && !bPendingConfirm && IsAvailableLoreSourceControl()
			? EVisibility::Visible
			: EVisibility::Collapsed;
	}

	EVisibility GetNoRevisionControlViewVisibility() const
	{
		return IsAvailableLoreSourceControl()
			? EVisibility::Collapsed
			: EVisibility::Visible;
	}

	EVisibility GetThrobberViewVisibility() const
	{
		return bPendingRefresh || bPendingConfirm
			? EVisibility::Visible
			: EVisibility::Collapsed;
	}

private:
	/** Property accessors */

	int32 GetNumConflicted() const
	{
		return Items.Num();
	}

	int32 GetNumRemaining() const
	{
		return GetNumConflicted() - GetNumResolved();
	}

	int32 GetNumMergeable() const
	{
		int32 NumMergeable = 0;

		for (const TSharedPtr<FLoreSourceControlConflictData>& Item : Items)
		{
			if (Item->bMergeable)
			{
				++NumMergeable;
			}
		}

		return NumMergeable;
	}

	int32 GetNumResolved() const
	{
		int32 NumResolved = 0;

		for (const TSharedPtr<FLoreSourceControlConflictData>& Item : Items)
		{
			EConflictResolveState ResolveState = Selections[Item->FileName];
			if (ResolveState != EConflictResolveState::None)
			{
				++NumResolved;
			}
		}

		return NumResolved;
	}

	int32 GetNumSelected() const
	{
		int32 NumSelected = 0;

		for (const TSharedPtr<FLoreSourceControlConflictData>& Item : Items)
		{
			EConflictResolveState ResolveState = Selections[Item->FileName];
			if (ResolveState == EConflictResolveState::Mine || ResolveState == EConflictResolveState::Theirs)
			{
				const bool bMergeable = Mergeable[Item->FileName];
				if (!bMergeable)
				{
					++NumSelected;
				}
			}
		}

		return NumSelected;
	}

	int32 GetNumMine() const
	{
		int32 NumMine = 0;

		for (const TSharedPtr<FLoreSourceControlConflictData>& Item : Items)
		{
			EConflictResolveState ResolveState = Selections[Item->FileName];
			if (ResolveState == EConflictResolveState::Mine)
			{
				++NumMine;
			}
		}

		return NumMine;
	}

	int32 GetNumTheirs() const
	{
		int32 NumTheirs = 0;

		for (const TSharedPtr<FLoreSourceControlConflictData>& Item : Items)
		{
			EConflictResolveState ResolveState = Selections[Item->FileName];
			if (ResolveState == EConflictResolveState::Theirs)
			{
				++NumTheirs;
			}
		}

		return NumTheirs;
	}

	int32 GetNumChangesToReload() const
	{
		int32 NumChangesToReload = 0;

		for (const TSharedPtr<FLoreSourceControlConflictData>& Item : Items)
		{
			if (!Item->bMergeable)
			{
				EConflictResolveState OldState = Item->ResolveState;
				EConflictResolveState NewState = Selections[Item->FileName];

				if (OldState == EConflictResolveState::None && NewState == EConflictResolveState::Theirs)
				{
					++NumChangesToReload;
				}
				if (OldState == EConflictResolveState::Mine && NewState == EConflictResolveState::Theirs)
				{
					++NumChangesToReload;
				}
				if (OldState == EConflictResolveState::Theirs && NewState == EConflictResolveState::Mine)
				{
					++NumChangesToReload;
				}
			}
		}

		return NumChangesToReload;
	}

private:
	/** Event handlers */

	void OnSourceControlConflictsChanged(const TArray<TSharedPtr<FLoreSourceControlConflictData>>& InItems)
	{
		check(IsInGameThread());

		Items = InItems;

		if (Items.Num() > 0)
		{
			for (TSharedPtr<FLoreSourceControlConflictData>& Item : Items)
			{
				Mergeable.Add(Item->FileName, Item->bMergeable);

				if (Item->bMergeable)
				{
					// For mergeable files, the ResolveState is updated externally.
					Selections.Add(Item->FileName, Item->ResolveState);
				}
				else
				{
					// For non-mergeable files, the user selection in the UI should be preserved.
					if (!Selections.Contains(Item->FileName))
					{
						Selections.Add(Item->FileName, Item->ResolveState);
					}
				}
			}
		}
		else
		{
			Mergeable.Empty();
			Selections.Empty();
		}

		RequestSort();

		bPendingRefresh = false;
	}

	TSharedRef<ITableRow> OnGenerateRowForList(TSharedPtr<FLoreSourceControlConflictData> InItem, const TSharedRef<STableViewBase>& OwnerTable)
	{
		TSharedRef<ITableRow> Row =
			SNew(SLoreSourceControlConflictResolutionListRow, OwnerTable)
			.ConflictWidget(SharedThis(this))
			.Controller(Controller)
			.Item(InItem)
			.IsVisibleSeperator_Lambda(
				[this, InItem]()
				{
					return ItemWithSeparator == InItem;
				}
			)
			.OnResolveStateChanged(this, &SLoreSourceControlConflictResolutionWidget::OnResolveStateChanged)
			.OnDiff(this, &SLoreSourceControlConflictResolutionWidget::OnDiff)
			.OnFocusViewport(this, &SLoreSourceControlConflictResolutionWidget::OnFocusViewport)
			.OnFocusContentBrowser(this, &SLoreSourceControlConflictResolutionWidget::OnFocusContentBrowser)
			.OnFocusReferenceViewer(this, &SLoreSourceControlConflictResolutionWidget::OnFocusReferenceViewer)
			.ResolveState_Lambda(
				[this, InItem]
				{
					if (EConflictResolveState* ResolveState = Selections.Find(InItem->FileName))
					{
						return *ResolveState;
					}
					else
					{
						return EConflictResolveState::None;
					}
				}
			);

		return Row;
	}

	FReply OnClickedResolveConflicts()
	{
		bool bConfirmNeeded = (GetNumTheirs() > 0);
		if (!bConfirmNeeded || Controller->ShowConfirmModal())
		{
			TArray<FString> Changes;
			if (ApplySelections(Changes, false))
			{
				bPendingConfirm = true;

				Controller->Confirm(
					FLoreSourceControlConflictsOperationCompleted::CreateSP(this, &SLoreSourceControlConflictResolutionWidget::OnCompleteResolveConflicts)
				);
			}
		}

		return FReply::Handled();
	}

	FReply OnClickedReloadLevel()
	{
		TArray<FString> Changes;
		ApplySelections(Changes, true);

		return FReply::Handled();
	}

	FReply OnClickedAllMine()
	{
		for (TPair<FString, EConflictResolveState>& Pair : Selections)
		{
			const bool bMergeable = Mergeable[Pair.Key];
			if (!bMergeable) // 'All Mine' doesn't apply to mergeable files.
			{
				Pair.Value = EConflictResolveState::Mine;
			}
		}

		return FReply::Handled();
	}

	FReply OnClickedAllTheirs()
	{
		for (TPair<FString, EConflictResolveState>& Pair : Selections)
		{
			const bool bMergeable = Mergeable[Pair.Key];
			if (!bMergeable) // 'All Theirs' doesn't apply to mergeable files.
			{
				Pair.Value = EConflictResolveState::Theirs;
			}
		}

		return FReply::Handled();
	}

	FReply OnClickedClear()
	{
		for (TPair<FString, EConflictResolveState>& Pair : Selections)
		{
			const bool bMergeable = Mergeable[Pair.Key];
			if (!bMergeable) // 'Clear' doesn't apply to mergeable files.
			{
				Pair.Value = EConflictResolveState::None;
			}
		}

		return FReply::Handled();
	}

private:
	/** Completion delegates */

	void OnCompleteResolveConflicts(EConflictOperationResult Result)
	{
		if (Result == EConflictOperationResult::Succeeded)
		{
			Controller->Refresh();
		}

		bPendingConfirm = false;
	}

private:
	/** Enabled / disabled delegates */

	bool IsEnabledResolveConflicts() const
	{
		int32 NumConflicted = GetNumConflicted();
		int32 NumResolved = GetNumResolved();
		return (NumConflicted == NumResolved);
	}

	bool IsEnabledReloadLevel() const
	{
		int32 NumChangesToReload = GetNumChangesToReload();
		return (NumChangesToReload > 0);
	}

	bool IsEnabledAllMine() const
	{
		int32 NumConflicted = GetNumConflicted();
		int32 NumMergeable = GetNumMergeable();
		return (NumConflicted > 0 && NumConflicted > NumMergeable);
	}

	bool IsEnabledAllTheirs() const
	{
		int32 NumConflicted = GetNumConflicted();
		int32 NumMergeable = GetNumMergeable();
		return (NumConflicted > 0 && NumConflicted > NumMergeable);
	}

	bool IsEnabledClear() const
	{
		int32 NumSelected = GetNumSelected();
		return (NumSelected > 0);
	}

	/** Availability */

	bool IsAvailableLoreSourceControl() const
	{
	#if WITH_EDITOR
		return
			ISourceControlModule::Get().IsEnabled() &&
			ISourceControlModule::Get().GetProvider().IsAvailable() &&
			ISourceControlModule::Get().GetProvider().GetName() == SourceControlProviders::GetLoreProviderName();
	#else
		return true;
	#endif
	}

private:
	/** Requests */

	void RequestConflicts()
	{
		if (!bPendingRefresh)
		{
			bPendingRefresh = true;

			Controller->Refresh();
		}
	}

	void RequestSort()
	{
		SortTree();

		ListView->RequestListRefresh();
	}

	/** Sorting */

	void SortTree()
	{
		// Sort the tree ascending alphabetically.
		// But sort mergeable items to the bottom.

		Items.Sort([](const TSharedPtr<FLoreSourceControlConflictData>& A, const TSharedPtr<FLoreSourceControlConflictData>& B)
			{
				const bool bIsMergeableA = A->bMergeable;
				const bool bIsMergeableB = B->bMergeable;
				if (bIsMergeableA != bIsMergeableB)
				{
					if (bIsMergeableA)
					{
						return false;
					}
					else /* bIsMergeableB */
					{
						return true;
					}
				}
				else if (bIsMergeableA && bIsMergeableB)
				{
					const FString FileNameA = FPaths::GetCleanFilename(A->FileName);
					const FString FileNameB = FPaths::GetCleanFilename(B->FileName);

					return FileNameA < FileNameB;
				}
				else
				{
					const FString& AssetNameA = A->GetAssetName();
					const FString& AssetNameB = B->GetAssetName();

					return AssetNameA < AssetNameB;
				}
			}
		);

		// The first mergeable item should display a separator item.

		TSharedPtr<FLoreSourceControlConflictData>* MergeableItem = Items.FindByPredicate(
			[](const TSharedPtr<FLoreSourceControlConflictData>& Item)
			{
				return Item->bMergeable;
			}
		);

		if (MergeableItem != nullptr && *MergeableItem != Items[0])
		{
			ItemWithSeparator = *MergeableItem;
		}
		else
		{
			ItemWithSeparator.Reset();
		}
	}

private:
	/** Icons */

	const FSlateBrush* GetClearAllImage() const
	{
		if (const ISlateStyle* EditorStyle = FSlateStyleRegistry::FindSlateStyle("DefaultRevisionControlStyle"))
		{
			return EditorStyle->GetBrush("RevisionControl.ConflictResolution.Clear");
		}
		return FAppStyle::Get().GetBrush("Icons.ArrowLeft");
	}

private:
	/** Utility */

	bool ApplySelectionsIfChanged(const TSharedPtr<FLoreSourceControlConflictData>& InItem)
	{
		EConflictResolveState OldState = InItem->ResolveState;
		EConflictResolveState NewState = Selections[InItem->FileName];
		if (OldState != NewState)
		{
			TArray<FString> Changes;
			return ApplySelections(Changes, true);
		}

		return true;
	}

	bool ApplySelections(TArray<FString>& OutChanges, bool bInteractive)
	{
		TArray<FString> ResolveMine;
		TArray<FString> ResolveTheirs;

		for (const TSharedPtr<FLoreSourceControlConflictData>& Item : Items)
		{
			EConflictResolveState OldState = Item->ResolveState;
			EConflictResolveState NewState = Selections[Item->FileName];

			if (OldState != NewState)
			{
				if (NewState == EConflictResolveState::Mine)
				{
					ResolveMine.Add(Item->FileName);
				}
				if (NewState == EConflictResolveState::Theirs)
				{
					ResolveTheirs.Add(Item->FileName);
				}
			}
		}

		if (Controller->Resolve(ResolveMine, ResolveTheirs, bInteractive))
		{
			OutChanges.Append(ResolveMine);
			OutChanges.Append(ResolveTheirs);
			return true;
		}

		return false;
	}

private:

	/** The input/output controller */
	TSharedPtr<ILoreSourceControlConflictResolutionController> Controller;

	/** The objects to display in the List View */
	TArray<TSharedPtr<FLoreSourceControlConflictData>> Items;

	/** The object to display with a separator in the List View */
	TSharedPtr<FLoreSourceControlConflictData> ItemWithSeparator;

	/** The ResolveState for each object in the List View */
	TMap<FString, EConflictResolveState> Selections;

	/** The Mergeable flag for each object in the List View */
	TMap<FString, bool> Mergeable;

	/** ListBox for displaying conflicting items */
	TSharedPtr<SExpandableListView<TSharedPtr<FLoreSourceControlConflictData>>> ListView;

	/** Styles */
	FButtonStyle ClearButtonStyle;

	/** Handles */
	FDelegateHandle ConflictsChangedDelegate;

	/** Whether currently waiting for data to arrive */
	bool bPendingRefresh;

	/** Whether currently waiting for confirm action to complete */
	bool bPendingConfirm;

}; // class SLoreSourceControlConflictResolutionWidget

/** Factory method */
TSharedRef<SWidget> MakeLoreSourceControlConflictResolution(const TSharedPtr<ILoreSourceControlConflictResolutionController>& Controller)
{
	return SNew(SLoreSourceControlConflictResolutionWidget)
		.Controller(Controller);
}

#undef LOCTEXT_NAMESPACE