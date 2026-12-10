// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Widgets/SCompoundWidget.h"
#include "Widgets/Views/SListView.h"

class STextBlock;
class SSearchBox;
class SCheckBox;
class SWindow;

/**
 * Read-only viewer over this session's engine log file. Used for diagnosing failed
 * cloud downloads and other surface-level errors. Opens as a separate top-level
 * window (non-modal), accessible from the File menu and auto-shown on download
 * errors.
 */
class SLogWindow : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SLogWindow)
		: _InitialErrorsOnly(false)
	{}
		/** Start with the "Errors and warnings only" filter pre-enabled. */
		SLATE_ARGUMENT(bool, InitialErrorsOnly)
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs);

	/**
	 * Open the log window as a separate top-level window. If a window is already
	 * open it is brought to front instead of duplicated. ParentWindow may be null.
	 */
	static void ShowWindow(TSharedPtr<SWindow> ParentWindow, bool bErrorsOnly = false);

	/** Re-read the log file from disk. Safe to call any time. */
	void Reload();

private:
	void RebuildFiltered();
	FReply OnRefreshClicked();
	FReply OnOpenExternalClicked();
	void OnSearchTextChanged(const FText& NewText);
	void OnErrorsOnlyChanged(ECheckBoxState NewState);
	TSharedRef<ITableRow> OnGenerateRow(TSharedPtr<FString> Line, const TSharedRef<STableViewBase>& OwnerTable);

	TArray<TSharedPtr<FString>> AllLines;
	TArray<TSharedPtr<FString>> FilteredLines;
	FString SearchText;
	bool bErrorsOnly = false;
	FString LogFilePath;

	TSharedPtr<SListView<TSharedPtr<FString>>> ListView;
	TSharedPtr<SSearchBox> SearchBox;
	TSharedPtr<SCheckBox> ErrorsOnlyCheckBox;
	TSharedPtr<STextBlock> StatusText;
};
