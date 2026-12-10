// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "Containers/UnrealString.h"
#include "Install/UnrealCanvasAssetPlan.h"
#include "Install/UnrealCanvasReleaseManifest.h"
#include "Styling/SlateTypes.h"
#include "Templates/SharedPointer.h"
#include "Widgets/DeclarativeSyntaxSupport.h"
#include "Widgets/SCompoundWidget.h"
#include "Widgets/Views/STreeView.h"

class ITableRow;
class STableViewBase;
class SWidget;
class SWindow;

/** A row of the dialog's tree: a choice, or one item of a choice under it. */
struct FUnrealCanvasComponentsDialogRow;

/** How the user left the components dialog. */
struct FUnrealCanvasComponentsAnswer
{
	/** The dialog was shown and closed. False when Slate refused the modal outright,
	 *  as it does in agent mode and unattended scripts: nobody saw the checkboxes. */
	bool bAnswered = false;

	/** The user chose Download, rather than closing the dialog. */
	bool bDownload = false;

	/** The ticked choices' item ids, whichever way the dialog closed. */
	TArray<FString> SelectedIds;
};

/**
 * The consent dialog for the optional components a release offers: one row per
 * choice with a checkbox, each opening onto its files with their size, license
 * and download host, and linking a page about it when the release names one.
 */
class SUnrealCanvasComponentsDialog : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SUnrealCanvasComponentsDialog) {}
		/** Must outlive the dialog. */
		SLATE_ARGUMENT(const UE::UnrealCanvasBridge::FUnrealCanvasReleaseInfo*, Manifest)
		SLATE_ARGUMENT(TArray<UE::UnrealCanvasBridge::FUnrealCanvasAssetChoice>, Choices)
		/** Item ids whose choices start unticked. */
		SLATE_ARGUMENT(TArray<FString>, DeclinedIds)
		SLATE_ARGUMENT(UE::UnrealCanvasBridge::FUnrealCanvasAssetInvocationParams, Params)
		SLATE_ARGUMENT(TWeakPtr<SWindow>, OwnerWindow)
	SLATE_END_ARGS()

	/** Ask modally which of the choices to download. */
	static FUnrealCanvasComponentsAnswer Ask(
		const UE::UnrealCanvasBridge::FUnrealCanvasReleaseInfo& Manifest,
		const TArray<UE::UnrealCanvasBridge::FUnrealCanvasAssetChoice>& Choices,
		const TArray<FString>& DeclinedIds,
		const UE::UnrealCanvasBridge::FUnrealCanvasAssetInvocationParams& Params,
		const TSharedPtr<const SWidget>& ParentWidget);

	void Construct(const FArguments& InArgs);

	/** The ticked choices' item ids, choice by choice. */
	TArray<FString> GetSelectedIds() const;

	bool WasConfirmed() const
	{
		return bConfirmed;
	}

private:
	using FRowPtr = TSharedPtr<FUnrealCanvasComponentsDialogRow>;

	TSharedRef<ITableRow> OnGenerateRow(FRowPtr Row, const TSharedRef<STableViewBase>& OwnerTable);
	void OnGetChildren(FRowPtr Row, TArray<FRowPtr>& OutChildren) const;
	TSharedRef<SWidget> MakeCell(const FName& ColumnName, const FUnrealCanvasComponentsDialogRow& Row, const TSharedRef<ITableRow>& TableRow);

	TSharedRef<SWidget> MakeComponentCell(const FUnrealCanvasComponentsDialogRow& Row, const TSharedRef<ITableRow>& TableRow);
	TSharedRef<SWidget> MakeLicenseCell(const FUnrealCanvasComponentsDialogRow& Row) const;
	TSharedRef<SWidget> MakeSourceCell(const FUnrealCanvasComponentsDialogRow& Row) const;
	TSharedRef<SWidget> MakeInfoCell(const FUnrealCanvasComponentsDialogRow& Row) const;

	/** The items a row stands for: its own item, or every item of its choice. */
	TArray<const UE::UnrealCanvasBridge::FUnrealCanvasAssetItem*> GetRowItems(const FUnrealCanvasComponentsDialogRow& Row) const;

	ECheckBoxState GetChoiceCheckState(int32 ChoiceIndex) const;
	void OnChoiceCheckStateChanged(ECheckBoxState NewState, int32 ChoiceIndex);

	FText GetSelectionSummary() const;
	FText GetDestinationsText() const;
	bool IsDownloadEnabled() const;
	FReply OnDownloadClicked();
	FReply OnNotNowClicked();

	const UE::UnrealCanvasBridge::FUnrealCanvasReleaseInfo* Manifest = nullptr;
	TArray<UE::UnrealCanvasBridge::FUnrealCanvasAssetChoice> Choices;
	UE::UnrealCanvasBridge::FUnrealCanvasAssetInvocationParams Params;
	TWeakPtr<SWindow> OwnerWindow;

	/** Parallel to Choices. */
	TArray<bool> ChoiceTicked;

	TArray<FRowPtr> RootRows;
	TSharedPtr<STreeView<FRowPtr>> TreeView;
	bool bConfirmed = false;
};
