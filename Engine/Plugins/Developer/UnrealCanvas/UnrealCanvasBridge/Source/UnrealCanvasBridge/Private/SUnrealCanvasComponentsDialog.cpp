// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "SUnrealCanvasComponentsDialog.h"

#include "Algo/AnyOf.h"
#include "Framework/Application/SlateApplication.h"
#include "GenericPlatform/GenericPlatformHttp.h"
#include "HAL/PlatformProcess.h"
#include "Internationalization/Text.h"
#include "Math/UnrealMathUtility.h"
#include "Styling/AppStyle.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SCheckBox.h"
#include "Widgets/Input/SHyperlink.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SNullWidget.h"
#include "Widgets/SWindow.h"
#include "Widgets/Text/STextBlock.h"
#include "Widgets/Views/SExpanderArrow.h"
#include "Widgets/Views/SHeaderRow.h"
#include "Widgets/Views/STableRow.h"

#define LOCTEXT_NAMESPACE "UnrealCanvasComponentsDialog"

struct FUnrealCanvasComponentsDialogRow
{
	int32 ChoiceIndex = INDEX_NONE;

	/** Null on a choice's own row. */
	const UE::UnrealCanvasBridge::FUnrealCanvasAssetItem* Item = nullptr;

	TArray<TSharedPtr<FUnrealCanvasComponentsDialogRow>> Children;
};

namespace
{
	const FName ComponentColumn(TEXT("Component"));
	const FName SizeColumn(TEXT("Size"));
	const FName LicenseColumn(TEXT("License"));
	const FName SourceColumn(TEXT("Source"));
	const FName InfoColumn(TEXT("Info"));

	using FRowPtr = TSharedPtr<FUnrealCanvasComponentsDialogRow>;
	using FMakeCell = TFunction<TSharedRef<SWidget>(const FName&, const TSharedRef<ITableRow>&)>;

	/** Hands each column to the dialog, which owns the state the cells read. */
	class SUnrealCanvasComponentsRow : public SMultiColumnTableRow<FRowPtr>
	{
	public:
		SLATE_BEGIN_ARGS(SUnrealCanvasComponentsRow) {}
			SLATE_ARGUMENT(FMakeCell, MakeCell)
		SLATE_END_ARGS()

		void Construct(const FArguments& InArgs, const TSharedRef<STableViewBase>& OwnerTable)
		{
			MakeCell = InArgs._MakeCell;
			SMultiColumnTableRow<FRowPtr>::Construct(FSuperRowType::FArguments().Padding(FMargin(0.0f, 2.0f)), OwnerTable);
		}

		virtual TSharedRef<SWidget> GenerateWidgetForColumn(const FName& ColumnName) override
		{
			return MakeCell(ColumnName, SharedThis(this));
		}

	private:
		FMakeCell MakeCell;
	};

	/** Each value once, in the order first seen. */
	FString JoinDistinct(const TArray<FString>& Values)
	{
		TArray<FString> Distinct;
		for (const FString& Value : Values)
		{
			if (!Value.IsEmpty())
			{
				Distinct.AddUnique(Value);
			}
		}
		return FString::Join(Distinct, TEXT(", "));
	}

	void OpenLinkedPage(FString Url)
	{
		FPlatformProcess::LaunchURL(*Url, nullptr, nullptr);
	}

	FText FormatSize(int64 Bytes)
	{
		FNumberFormattingOptions Options;
		Options.MaximumFractionalDigits = 1;
		return FText::AsMemory(static_cast<uint64>(FMath::Max<int64>(0, Bytes)), &Options);
	}
}

FUnrealCanvasComponentsAnswer SUnrealCanvasComponentsDialog::Ask(
	const UE::UnrealCanvasBridge::FUnrealCanvasReleaseInfo& Manifest,
	const TArray<UE::UnrealCanvasBridge::FUnrealCanvasAssetChoice>& Choices,
	const TArray<FString>& DeclinedIds,
	const UE::UnrealCanvasBridge::FUnrealCanvasAssetInvocationParams& Params,
	const TSharedPtr<const SWidget>& ParentWidget)
{
	const TSharedRef<SWindow> Window = SNew(SWindow)
		.Title(LOCTEXT("Title", "Download additional Unreal Canvas components"))
		.SizingRule(ESizingRule::UserSized)
		.ClientSize(FVector2f(820.0f, 440.0f))
		.SupportsMinimize(false)
		.SupportsMaximize(false);

	const TSharedRef<SUnrealCanvasComponentsDialog> Dialog = SNew(SUnrealCanvasComponentsDialog)
		.Manifest(&Manifest)
		.Choices(Choices)
		.DeclinedIds(DeclinedIds)
		.Params(Params)
		.OwnerWindow(Window);
	Window->SetContent(Dialog);

	// A modal Slate refuses is never added, so it never closes either: only a dialog
	// someone saw reports a close, by its buttons or the title bar's.
	const TSharedRef<bool> bClosed = MakeShared<bool>(false);
	Window->SetOnWindowClosed(FOnWindowClosed::CreateLambda([bClosed](const TSharedRef<SWindow>&)
	{
		*bClosed = true;
	}));

	FSlateApplication::Get().AddModalWindow(Window, ParentWidget);

	FUnrealCanvasComponentsAnswer Answer;
	Answer.bAnswered = *bClosed;
	Answer.bDownload = Answer.bAnswered && Dialog->WasConfirmed();
	Answer.SelectedIds = Dialog->GetSelectedIds();
	return Answer;
}

void SUnrealCanvasComponentsDialog::Construct(const FArguments& InArgs)
{
	using namespace UE::UnrealCanvasBridge;

	Manifest = InArgs._Manifest;
	Choices = InArgs._Choices;
	Params = InArgs._Params;
	OwnerWindow = InArgs._OwnerWindow;
	check(Manifest);

	ChoiceTicked.Reserve(Choices.Num());
	for (int32 ChoiceIndex = 0; ChoiceIndex < Choices.Num(); ++ChoiceIndex)
	{
		const FUnrealCanvasAssetChoice& Choice = Choices[ChoiceIndex];
		ChoiceTicked.Add(!WasChoiceDeclined(Choice, InArgs._DeclinedIds));

		const FRowPtr ChoiceRow = MakeShared<FUnrealCanvasComponentsDialogRow>();
		ChoiceRow->ChoiceIndex = ChoiceIndex;

		// A row of one file already shows that file's size, license and host.
		if (Choice.ItemIds.Num() > 1)
		{
			for (const FString& Id : Choice.ItemIds)
			{
				if (const FUnrealCanvasAssetItem* Item = Manifest->FindAsset(Id))
				{
					const FRowPtr ItemRow = MakeShared<FUnrealCanvasComponentsDialogRow>();
					ItemRow->ChoiceIndex = ChoiceIndex;
					ItemRow->Item = Item;
					ChoiceRow->Children.Add(ItemRow);
				}
			}
		}
		RootRows.Add(ChoiceRow);
	}

	TSharedPtr<SHeaderRow> HeaderRow;

	ChildSlot
	[
		SNew(SBorder)
		.BorderImage(FAppStyle::GetBrush("ToolPanel.GroupBorder"))
		.Padding(16.0f)
		[
			SNew(SVerticalBox)

			+ SVerticalBox::Slot()
			.AutoHeight()
			.Padding(0.0f, 0.0f, 0.0f, 12.0f)
			[
				SNew(STextBlock)
				.Text(LOCTEXT("Intro",
					"Choose which optional components to download. Unreal Canvas works without them, with the nodes that need them disabled."))
				.AutoWrapText(true)
			]

			+ SVerticalBox::Slot()
			.FillHeight(1.0f)
			[
				SNew(SBorder)
				.BorderImage(FAppStyle::GetBrush("Brushes.Recessed"))
				.Padding(0.0f)
				[
					SAssignNew(TreeView, STreeView<FRowPtr>)
					.TreeItemsSource(&RootRows)
					.SelectionMode(ESelectionMode::None)
					.OnGenerateRow(this, &SUnrealCanvasComponentsDialog::OnGenerateRow)
					.OnGetChildren(this, &SUnrealCanvasComponentsDialog::OnGetChildren)
					.HeaderRow
					(
						SAssignNew(HeaderRow, SHeaderRow)

						+ SHeaderRow::Column(ComponentColumn)
						.DefaultLabel(LOCTEXT("ComponentColumn", "Component"))
						.FillWidth(0.45f)

						+ SHeaderRow::Column(SizeColumn)
						.DefaultLabel(LOCTEXT("SizeColumn", "Size"))
						.FixedWidth(90.0f)
						.HAlignHeader(HAlign_Right)
						.HAlignCell(HAlign_Right)

						+ SHeaderRow::Column(LicenseColumn)
						.DefaultLabel(LOCTEXT("LicenseColumn", "License"))
						.FillWidth(0.2f)

						+ SHeaderRow::Column(SourceColumn)
						.DefaultLabel(LOCTEXT("SourceColumn", "Downloaded from"))
						.FillWidth(0.35f)
					)
				]
			]

			+ SVerticalBox::Slot()
			.AutoHeight()
			.Padding(0.0f, 12.0f, 0.0f, 0.0f)
			[
				SNew(STextBlock)
				.Text(this, &SUnrealCanvasComponentsDialog::GetSelectionSummary)
			]

			+ SVerticalBox::Slot()
			.AutoHeight()
			.Padding(0.0f, 4.0f, 0.0f, 0.0f)
			[
				SNew(STextBlock)
				.Text(this, &SUnrealCanvasComponentsDialog::GetDestinationsText)
				.AutoWrapText(true)
			]

			+ SVerticalBox::Slot()
			.AutoHeight()
			.Padding(0.0f, 4.0f, 0.0f, 0.0f)
			[
				SNew(STextBlock)
				.Text(LOCTEXT("NetworkNote",
					"Unlike the Unreal Canvas server itself, these are fetched over the network from the hosts listed, and each is checked against a checksum included with Unreal Canvas."))
				.ColorAndOpacity(FSlateColor::UseSubduedForeground())
				.AutoWrapText(true)
			]

			+ SVerticalBox::Slot()
			.AutoHeight()
			.HAlign(HAlign_Right)
			.Padding(0.0f, 16.0f, 0.0f, 0.0f)
			[
				SNew(SHorizontalBox)

				+ SHorizontalBox::Slot()
				.AutoWidth()
				.Padding(0.0f, 0.0f, 8.0f, 0.0f)
				[
					SNew(SButton)
					.ButtonStyle(&FAppStyle::Get().GetWidgetStyle<FButtonStyle>("PrimaryButton"))
					.Text(LOCTEXT("Download", "Download"))
					.IsEnabled(this, &SUnrealCanvasComponentsDialog::IsDownloadEnabled)
					.OnClicked(this, &SUnrealCanvasComponentsDialog::OnDownloadClicked)
				]

				+ SHorizontalBox::Slot()
				.AutoWidth()
				[
					SNew(SButton)
					.Text(LOCTEXT("NotNow", "Not Now"))
					.OnClicked(this, &SUnrealCanvasComponentsDialog::OnNotNowClicked)
				]
			]
		]
	];

	// Only when a row has a page to link, so a release that names none keeps the columns it had.
	if (Algo::AnyOf(Choices, [](const FUnrealCanvasAssetChoice& Choice) { return !Choice.InfoUrl.IsEmpty(); }))
	{
		HeaderRow->AddColumn(
			SHeaderRow::Column(InfoColumn)
			.DefaultLabel(LOCTEXT("InfoColumn", "About"))
			.FixedWidth(90.0f));
	}
}

TArray<FString> SUnrealCanvasComponentsDialog::GetSelectedIds() const
{
	TArray<FString> Ids;
	for (int32 ChoiceIndex = 0; ChoiceIndex < Choices.Num(); ++ChoiceIndex)
	{
		if (ChoiceTicked[ChoiceIndex])
		{
			Ids.Append(Choices[ChoiceIndex].ItemIds);
		}
	}
	return Ids;
}

TSharedRef<ITableRow> SUnrealCanvasComponentsDialog::OnGenerateRow(FRowPtr Row, const TSharedRef<STableViewBase>& OwnerTable)
{
	const TWeakPtr<SUnrealCanvasComponentsDialog> WeakDialog = SharedThis(this);
	return SNew(SUnrealCanvasComponentsRow, OwnerTable)
		.MakeCell([WeakDialog, Row](const FName& ColumnName, const TSharedRef<ITableRow>& TableRow) -> TSharedRef<SWidget>
		{
			const TSharedPtr<SUnrealCanvasComponentsDialog> Dialog = WeakDialog.Pin();
			return Dialog ? Dialog->MakeCell(ColumnName, *Row, TableRow) : SNullWidget::NullWidget;
		});
}

void SUnrealCanvasComponentsDialog::OnGetChildren(FRowPtr Row, TArray<FRowPtr>& OutChildren) const
{
	OutChildren = Row->Children;
}

TSharedRef<SWidget> SUnrealCanvasComponentsDialog::MakeCell(
	const FName& ColumnName,
	const FUnrealCanvasComponentsDialogRow& Row,
	const TSharedRef<ITableRow>& TableRow)
{
	if (ColumnName == ComponentColumn)
	{
		return MakeComponentCell(Row, TableRow);
	}
	if (ColumnName == LicenseColumn)
	{
		return MakeLicenseCell(Row);
	}
	if (ColumnName == SourceColumn)
	{
		return MakeSourceCell(Row);
	}
	if (ColumnName == InfoColumn)
	{
		return MakeInfoCell(Row);
	}

	int64 Size = 0;
	if (Row.Item)
	{
		const UE::UnrealCanvasBridge::FUnrealCanvasAssetPlatform* Platform = Row.Item->FindPlatform(Params.PlatformKey);
		Size = Platform ? Platform->Size : 0;
	}
	else
	{
		Size = Choices[Row.ChoiceIndex].Size;
	}
	return SNew(SBox)
		.VAlign(VAlign_Center)
		.Padding(4.0f, 0.0f)
		[
			SNew(STextBlock)
			.Text(FormatSize(Size))
		];
}

TSharedRef<SWidget> SUnrealCanvasComponentsDialog::MakeComponentCell(
	const FUnrealCanvasComponentsDialogRow& Row,
	const TSharedRef<ITableRow>& TableRow)
{
	const TSharedRef<SHorizontalBox> Cell = SNew(SHorizontalBox)
		+ SHorizontalBox::Slot()
		.AutoWidth()
		.VAlign(VAlign_Center)
		[
			SNew(SExpanderArrow, TableRow)
			.IndentAmount(20.0f)
		];

	if (Row.Item)
	{
		Cell->AddSlot()
		.FillWidth(1.0f)
		.VAlign(VAlign_Center)
		[
			SNew(STextBlock)
			.Text(FText::FromString(Row.Item->Label))
			.ToolTipText(FText::FromString(Row.Item->Summary))
			.ColorAndOpacity(FSlateColor::UseSubduedForeground())
		];
		return Cell;
	}

	const UE::UnrealCanvasBridge::FUnrealCanvasAssetChoice& Choice = Choices[Row.ChoiceIndex];
	Cell->AddSlot()
	.FillWidth(1.0f)
	.VAlign(VAlign_Center)
	[
		SNew(SCheckBox)
		.IsChecked(this, &SUnrealCanvasComponentsDialog::GetChoiceCheckState, Row.ChoiceIndex)
		.OnCheckStateChanged(this, &SUnrealCanvasComponentsDialog::OnChoiceCheckStateChanged, Row.ChoiceIndex)
		.ToolTipText(FText::FromString(Choice.Summary))
		[
			SNew(STextBlock)
			.Text(FText::FromString(Choice.Label))
		]
	];
	return Cell;
}

TSharedRef<SWidget> SUnrealCanvasComponentsDialog::MakeLicenseCell(const FUnrealCanvasComponentsDialogRow& Row) const
{
	const TArray<const UE::UnrealCanvasBridge::FUnrealCanvasAssetItem*> Items = GetRowItems(Row);

	TArray<FString> Licenses;
	TArray<FString> Urls;
	for (const UE::UnrealCanvasBridge::FUnrealCanvasAssetItem* Item : Items)
	{
		Licenses.Add(Item->License);
		Urls.AddUnique(Item->LicenseUrl);
	}
	const FString LicenseText = JoinDistinct(Licenses);

	// A choice whose items point at different pages links none of them itself; each
	// item's own row, one level down, links its page.
	const TSharedRef<SBox> Cell = SNew(SBox).HAlign(HAlign_Left).VAlign(VAlign_Center).Padding(4.0f, 0.0f);
	if (Urls.Num() == 1 && !Urls[0].IsEmpty())
	{
		const FString Url = Urls[0];
		Cell->SetContent(
			SNew(SHyperlink)
			.Text(LicenseText.IsEmpty() ? LOCTEXT("LicenseLink", "License") : FText::FromString(LicenseText))
			.ToolTipText(FText::FromString(Url))
			.OnNavigate_Static(&OpenLinkedPage, Url));
	}
	else
	{
		Cell->SetContent(
			SNew(STextBlock)
			.Text(FText::FromString(LicenseText)));
	}
	return Cell;
}

TSharedRef<SWidget> SUnrealCanvasComponentsDialog::MakeSourceCell(const FUnrealCanvasComponentsDialogRow& Row) const
{
	TArray<FString> Hosts;
	TArray<FString> Urls;
	for (const UE::UnrealCanvasBridge::FUnrealCanvasAssetItem* Item : GetRowItems(Row))
	{
		if (const UE::UnrealCanvasBridge::FUnrealCanvasAssetPlatform* Platform = Item->FindPlatform(Params.PlatformKey))
		{
			Hosts.Add(FGenericPlatformHttp::GetUrlDomain(Platform->Url));
			Urls.Add(Platform->Url);
		}
	}

	return SNew(SBox)
		.VAlign(VAlign_Center)
		.Padding(4.0f, 0.0f)
		[
			SNew(STextBlock)
			.Text(FText::FromString(JoinDistinct(Hosts)))
			.ToolTipText(FText::FromString(FString::Join(Urls, TEXT("\n"))))
			.OverflowPolicy(ETextOverflowPolicy::Ellipsis)
		];
}

TSharedRef<SWidget> SUnrealCanvasComponentsDialog::MakeInfoCell(const FUnrealCanvasComponentsDialogRow& Row) const
{
	const TSharedRef<SBox> Cell = SNew(SBox).HAlign(HAlign_Left).VAlign(VAlign_Center).Padding(4.0f, 0.0f);

	// The page is about the feature, so its files' rows do not repeat the link.
	if (Row.Item == nullptr && !Choices[Row.ChoiceIndex].InfoUrl.IsEmpty())
	{
		const FString Url = Choices[Row.ChoiceIndex].InfoUrl;
		Cell->SetContent(
			SNew(SHyperlink)
			.Text(LOCTEXT("LearnMore", "Learn more"))
			.ToolTipText(FText::FromString(Url))
			.OnNavigate_Static(&OpenLinkedPage, Url));
	}
	return Cell;
}

TArray<const UE::UnrealCanvasBridge::FUnrealCanvasAssetItem*> SUnrealCanvasComponentsDialog::GetRowItems(
	const FUnrealCanvasComponentsDialogRow& Row) const
{
	TArray<const UE::UnrealCanvasBridge::FUnrealCanvasAssetItem*> Items;
	if (Row.Item)
	{
		Items.Add(Row.Item);
		return Items;
	}
	for (const FString& Id : Choices[Row.ChoiceIndex].ItemIds)
	{
		if (const UE::UnrealCanvasBridge::FUnrealCanvasAssetItem* Item = Manifest->FindAsset(Id))
		{
			Items.Add(Item);
		}
	}
	return Items;
}

ECheckBoxState SUnrealCanvasComponentsDialog::GetChoiceCheckState(int32 ChoiceIndex) const
{
	return ChoiceTicked[ChoiceIndex] ? ECheckBoxState::Checked : ECheckBoxState::Unchecked;
}

void SUnrealCanvasComponentsDialog::OnChoiceCheckStateChanged(ECheckBoxState NewState, int32 ChoiceIndex)
{
	ChoiceTicked[ChoiceIndex] = NewState == ECheckBoxState::Checked;
}

FText SUnrealCanvasComponentsDialog::GetSelectionSummary() const
{
	int32 TickedCount = 0;
	int64 TickedBytes = 0;
	for (int32 ChoiceIndex = 0; ChoiceIndex < Choices.Num(); ++ChoiceIndex)
	{
		if (ChoiceTicked[ChoiceIndex])
		{
			++TickedCount;
			TickedBytes += Choices[ChoiceIndex].Size;
		}
	}
	return FText::Format(LOCTEXT("SelectionSummary", "{0} of {1} selected. Total download: {2}"),
		FText::AsNumber(TickedCount),
		FText::AsNumber(Choices.Num()),
		FormatSize(TickedBytes));
}

FText SUnrealCanvasComponentsDialog::GetDestinationsText() const
{
	using namespace UE::UnrealCanvasBridge;

	// Named from the same resolver the runner's default mirrors, so the dialog cannot
	// promise a location the download does not use.
	TArray<FString> Roots;
	for (int32 ChoiceIndex = 0; ChoiceIndex < Choices.Num(); ++ChoiceIndex)
	{
		if (!ChoiceTicked[ChoiceIndex])
		{
			continue;
		}
		for (const FString& Id : Choices[ChoiceIndex].ItemIds)
		{
			if (const FUnrealCanvasAssetItem* Item = Manifest->FindAsset(Id))
			{
				Roots.Add(ResolveAssetRoot(*Item, Params.LocalRoot, Params.SharedRoot));
			}
		}
	}

	const FString Joined = JoinDistinct(Roots);
	if (Joined.IsEmpty())
	{
		return FText::GetEmpty();
	}
	return FText::Format(LOCTEXT("Destinations", "Installs to: {0}"), FText::FromString(Joined));
}

bool SUnrealCanvasComponentsDialog::IsDownloadEnabled() const
{
	return Algo::AnyOf(ChoiceTicked);
}

FReply SUnrealCanvasComponentsDialog::OnDownloadClicked()
{
	bConfirmed = true;
	if (const TSharedPtr<SWindow> Window = OwnerWindow.Pin())
	{
		Window->RequestDestroyWindow();
	}
	return FReply::Handled();
}

FReply SUnrealCanvasComponentsDialog::OnNotNowClicked()
{
	if (const TSharedPtr<SWindow> Window = OwnerWindow.Pin())
	{
		Window->RequestDestroyWindow();
	}
	return FReply::Handled();
}

#undef LOCTEXT_NAMESPACE
