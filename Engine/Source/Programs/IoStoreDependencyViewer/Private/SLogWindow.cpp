// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "SLogWindow.h"

#include "Framework/Application/SlateApplication.h"
#include "GenericPlatform/GenericPlatformOutputDevices.h"
#include "HAL/PlatformProcess.h"
#include "Misc/FileHelper.h"
#include "Styling/AppStyle.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SCheckBox.h"
#include "Widgets/Input/SSearchBox.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SWindow.h"
#include "Widgets/Text/STextBlock.h"
#include "Widgets/Views/STableRow.h"

#define LOCTEXT_NAMESPACE "SLogWindow"

namespace
{
	// Single live window per session — reused across all "Show Log..." invocations.
	// Weak so the UI thread can release the SWindow when the user closes it. We track
	// the content widget separately so the focus-existing path can also re-read the
	// log file (otherwise re-opening a stale window would still show old content).
	TWeakPtr<SWindow> GLogWindow;
	TWeakPtr<SLogWindow> GLogWindowContent;
}

void SLogWindow::Construct(const FArguments& InArgs)
{
	bErrorsOnly = InArgs._InitialErrorsOnly;
	LogFilePath = FGenericPlatformOutputDevices::GetAbsoluteLogFilename();

	ChildSlot
	[
		SNew(SVerticalBox)

		// Toolbar
		+ SVerticalBox::Slot()
		.AutoHeight()
		.Padding(4.0f)
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot()
			.FillWidth(1.0f)
			[
				SAssignNew(SearchBox, SSearchBox)
				.HintText(LOCTEXT("LogSearchHint", "Filter log lines..."))
				.OnTextChanged(this, &SLogWindow::OnSearchTextChanged)
			]
			+ SHorizontalBox::Slot()
			.AutoWidth()
			.VAlign(VAlign_Center)
			.Padding(8.0f, 0.0f, 0.0f, 0.0f)
			[
				SAssignNew(ErrorsOnlyCheckBox, SCheckBox)
				.IsChecked(bErrorsOnly ? ECheckBoxState::Checked : ECheckBoxState::Unchecked)
				.OnCheckStateChanged(this, &SLogWindow::OnErrorsOnlyChanged)
				[
					SNew(STextBlock).Text(LOCTEXT("ErrorsOnly", "Errors and warnings only"))
				]
			]
			+ SHorizontalBox::Slot()
			.AutoWidth()
			.Padding(8.0f, 0.0f, 0.0f, 0.0f)
			[
				SNew(SButton)
				.Text(LOCTEXT("Refresh", "Refresh"))
				.ToolTipText(LOCTEXT("RefreshTooltip", "Re-read the log file from disk"))
				.OnClicked(this, &SLogWindow::OnRefreshClicked)
			]
			+ SHorizontalBox::Slot()
			.AutoWidth()
			.Padding(4.0f, 0.0f, 0.0f, 0.0f)
			[
				SNew(SButton)
				.Text(LOCTEXT("OpenExternal", "Open in Notepad"))
				.ToolTipText(LOCTEXT("OpenExternalTooltip", "Open the log file in the system text editor"))
				.OnClicked(this, &SLogWindow::OnOpenExternalClicked)
			]
		]

		// List
		+ SVerticalBox::Slot()
		.FillHeight(1.0f)
		.Padding(4.0f, 0.0f, 4.0f, 0.0f)
		[
			SNew(SBorder)
			.BorderImage(FAppStyle::GetBrush("ToolPanel.GroupBorder"))
			.Padding(2.0f)
			[
				SAssignNew(ListView, SListView<TSharedPtr<FString>>)
				.ListItemsSource(&FilteredLines)
				.OnGenerateRow(this, &SLogWindow::OnGenerateRow)
				.SelectionMode(ESelectionMode::Multi)
			]
		]

		// Status footer (file path + line count)
		+ SVerticalBox::Slot()
		.AutoHeight()
		.Padding(4.0f)
		[
			SAssignNew(StatusText, STextBlock)
			.Font(FAppStyle::GetFontStyle("SmallFont"))
			.ColorAndOpacity(FLinearColor(0.7f, 0.7f, 0.7f))
		]
	];

	Reload();
}

void SLogWindow::Reload()
{
	AllLines.Reset();

	FString FileContents;
	if (!FFileHelper::LoadFileToString(FileContents, *LogFilePath))
	{
		if (StatusText.IsValid())
		{
			StatusText->SetText(FText::FromString(FString::Printf(TEXT("Failed to read log: %s"), *LogFilePath)));
		}
		RebuildFiltered();
		return;
	}

	TArray<FString> Lines;
	FileContents.ParseIntoArrayLines(Lines, /*bCullEmpty*/ false);
	AllLines.Reserve(Lines.Num());
	for (FString& Line : Lines)
	{
		AllLines.Add(MakeShared<FString>(MoveTemp(Line)));
	}

	RebuildFiltered();

	// Scroll to the bottom so the user lands on the most recent activity.
	if (ListView.IsValid() && FilteredLines.Num() > 0)
	{
		ListView->RequestScrollIntoView(FilteredLines.Last());
	}
}

void SLogWindow::RebuildFiltered()
{
	FilteredLines.Reset();
	FilteredLines.Reserve(AllLines.Num());

	for (const TSharedPtr<FString>& Line : AllLines)
	{
		if (!Line.IsValid())
		{
			continue;
		}
		const FString& Str = *Line;
		if (bErrorsOnly)
		{
			// Engine log format: "[ts][frame]LogCategory: Verbosity: message"
			// Match on the verbosity tokens rather than the word "error"/"warning" anywhere,
			// so we don't pick up the literal "Error" in a filename.
			if (!Str.Contains(TEXT(": Error:")) && !Str.Contains(TEXT(": Warning:")))
			{
				continue;
			}
		}
		if (!SearchText.IsEmpty() && !Str.Contains(SearchText))
		{
			continue;
		}
		FilteredLines.Add(Line);
	}

	if (ListView.IsValid())
	{
		ListView->RequestListRefresh();
	}

	if (StatusText.IsValid())
	{
		StatusText->SetText(FText::FromString(FString::Printf(
			TEXT("%d / %d lines  |  %s"),
			FilteredLines.Num(),
			AllLines.Num(),
			*LogFilePath)));
	}
}

FReply SLogWindow::OnRefreshClicked()
{
	Reload();
	return FReply::Handled();
}

FReply SLogWindow::OnOpenExternalClicked()
{
	FPlatformProcess::LaunchFileInDefaultExternalApplication(*LogFilePath);
	return FReply::Handled();
}

void SLogWindow::OnSearchTextChanged(const FText& NewText)
{
	SearchText = NewText.ToString();
	RebuildFiltered();
}

void SLogWindow::OnErrorsOnlyChanged(ECheckBoxState NewState)
{
	bErrorsOnly = (NewState == ECheckBoxState::Checked);
	RebuildFiltered();
}

TSharedRef<ITableRow> SLogWindow::OnGenerateRow(TSharedPtr<FString> Line, const TSharedRef<STableViewBase>& OwnerTable)
{
	const FString& Str = Line.IsValid() ? *Line : FString();
	// Tint errors / warnings so they stand out in the dense default-color stream.
	FLinearColor Color = FLinearColor::White;
	if (Str.Contains(TEXT(": Error:")))
	{
		Color = FLinearColor(1.0f, 0.45f, 0.45f);
	}
	else if (Str.Contains(TEXT(": Warning:")))
	{
		Color = FLinearColor(1.0f, 0.85f, 0.4f);
	}

	return SNew(STableRow<TSharedPtr<FString>>, OwnerTable)
		[
			SNew(STextBlock)
			.Text(FText::FromString(Str))
			.Font(FAppStyle::GetFontStyle("MonospacedText"))
			.ColorAndOpacity(Color)
		];
}

void SLogWindow::ShowWindow(TSharedPtr<SWindow> ParentWindow, bool bErrorsOnly)
{
	// Reuse a single live window across invocations — focus it and refresh contents
	// so the user sees latest log activity, instead of spawning a duplicate.
	if (TSharedPtr<SWindow> Existing = GLogWindow.Pin())
	{
		if (TSharedPtr<SLogWindow> ExistingContent = GLogWindowContent.Pin())
		{
			ExistingContent->Reload();
		}
		Existing->BringToFront();
		return;
	}

	TSharedRef<SWindow> NewWindow = SNew(SWindow)
		.Title(LOCTEXT("LogWindowTitle", "IoStoreDependencyViewer Log"))
		.ClientSize(FVector2D(1100.0f, 600.0f))
		.SupportsMaximize(true)
		.SupportsMinimize(true);

	TSharedRef<SLogWindow> Content = SNew(SLogWindow).InitialErrorsOnly(bErrorsOnly);
	NewWindow->SetContent(Content);
	GLogWindow = NewWindow;
	GLogWindowContent = Content;

	if (ParentWindow.IsValid())
	{
		FSlateApplication::Get().AddWindowAsNativeChild(NewWindow, ParentWindow.ToSharedRef(), /*bShowImmediately*/ true);
	}
	else
	{
		FSlateApplication::Get().AddWindow(NewWindow);
	}
}

#undef LOCTEXT_NAMESPACE
