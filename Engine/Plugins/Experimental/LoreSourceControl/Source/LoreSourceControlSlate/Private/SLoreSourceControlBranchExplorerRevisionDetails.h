// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "Containers/UnrealString.h"
#include "Delegates/Delegate.h"
#include "Layout/Visibility.h"
#include "Templates/SharedPointer.h"
#include "Widgets/DeclarativeSyntaxSupport.h"
#include "Widgets/SCompoundWidget.h"
#include "Widgets/Views/SListView.h"

class FText;
class ILoreSourceControlBranchExplorerController;
class SBox;
struct FLoreBranchExplorerRevisionData;
struct FLoreBranchExplorerRevisionFileData;

DECLARE_DELEGATE_TwoParams(FOnShowRevisionInOtherView, const FString& /*InBranchId*/, const FString& /*InRevisionId*/);

/** Details of the revision selected in the branch explorer, with the files it changed */
class SLoreSourceControlBranchExplorerRevisionDetails : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SLoreSourceControlBranchExplorerRevisionDetails) {}
		SLATE_ARGUMENT(TSharedPtr<ILoreSourceControlBranchExplorerController>, Controller)
		/** Shows the given revision on the opposite view */
		SLATE_EVENT(FOnShowRevisionInOtherView, OnShowRevisionInOtherView)
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs);
	virtual ~SLoreSourceControlBranchExplorerRevisionDetails() override;

	virtual void Tick(const FGeometry& AllottedGeometry, const double InCurrentTime, const float InDeltaTime) override;

	/** Requests the selected revision's details again once the panel is visible */
	void RefreshDetails();

private:
	/** Branch, author, date and description of the shown revision */
	TSharedRef<SWidget> MakeSummary();
	/** Number of modified, deleted and added files */
	TSharedRef<SWidget> MakeChangeCounts();
	TSharedRef<SWidget> MakeFileList();
	TSharedRef<ITableRow> OnGenerateFileRow(TSharedPtr<FLoreBranchExplorerRevisionFileData> InItem, const TSharedRef<STableViewBase>& InOwnerTable);

	void OnRevisionSelected(const FString& InBranchId, const FString& InRevisionId);
	void OnRevisionDetailsChanged(const FString& InRevisionId);
	/** Shows what is cached of the selected revision */
	void UpdateDetailsView();

	bool IsLoadingRevision() const;
	bool IsLoadingFiles() const;
	EVisibility GetSyncButtonVisibility() const;
	/** Takes the place of the sync button on the synced revision while rewound */
	EVisibility GetRestoreAsLatestButtonVisibility() const;
	/** Revision actions only show while the panel is hovered */
	EVisibility GetHoverActionVisibility() const;
	/** The given count, or a dash until the files are listed */
	FText GetCountText(int32 InCount) const;

	TSharedPtr<ILoreSourceControlBranchExplorerController> Controller;
	FOnShowRevisionInOtherView OnShowRevisionInOtherViewDelegate;

	/** The branch the selected revision is shown from, whose cache holds it */
	FString BranchId;
	/** The selected revision, empty for none */
	FString RevisionId;
	/** The revision shown, null until fetched */
	TSharedPtr<FLoreBranchExplorerRevisionData> Revision;
	/** Set until the details are requested, which waits for the panel to be visible */
	bool bIsDetailsRequestPending = false;

	/** Files listed, must be kept alive for SListView */
	TArray<TSharedPtr<FLoreBranchExplorerRevisionFileData>> Files;
	int32 NumModified = 0;
	int32 NumRemoved = 0;
	int32 NumAdded = 0;

	TSharedPtr<SBox> SummaryBox;
	TSharedPtr<SListView<TSharedPtr<FLoreBranchExplorerRevisionFileData>>> FileListView;
};
