// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "ISourceControlState.h"
#include "LoreSourceControlSchema.h"

class FLoreSourceControlRevision;

enum class ELoreState : uint8
{
	Unknown,
	Unchanged,
	Added,
	Deleted,
	Modified,
	Ignored,
};

enum class ELoreConflictState : uint8
{
	None,
	Conflict,
	Resolved,
};

enum class ELoreResolveState : uint8
{
	None,
	Mine,
	Theirs,
	Base,
	Merge,
	AutoMerge
};

typedef TSharedRef<class FLoreSourceControlState, ESPMode::ThreadSafe> FLoreSourceControlStateRef;
typedef TSharedPtr<class FLoreSourceControlState, ESPMode::ThreadSafe> FLoreSourceControlStatePtr;

class FLoreSourceControlState : public ISourceControlState
{
public:
	FLoreSourceControlState(const FString& InLocalFilename)
		: History()
		, Filename(InLocalFilename)
		, OtherUserLocked()
		, OtherUserLockedId()
		, TimeStamp(0)
		, State(ELoreState::Unknown)
		, ConflictState(ELoreConflictState::None)
		, ResolveState(ELoreResolveState::None)
		, bAtHead(true)
		, bLocked(false)
		, bLockedByOther(false)
		, bExclusive(false)
		, bMergeable(false)
		, bMerged(false)
		, bExtended(false)
	{
	}

	/** ISourceControlState interface */
	virtual int32 GetHistorySize() const override;
	virtual TSharedPtr<class ISourceControlRevision, ESPMode::ThreadSafe> GetHistoryItem(int32 HistoryIndex) const override;
	virtual TSharedPtr<class ISourceControlRevision, ESPMode::ThreadSafe> FindHistoryRevision(int32 RevisionNumber) const override;
	virtual TSharedPtr<class ISourceControlRevision, ESPMode::ThreadSafe> FindHistoryRevision(const FString& InRevision) const override;
	virtual TSharedPtr<class ISourceControlRevision, ESPMode::ThreadSafe> GetCurrentRevision() const override;
	virtual FResolveInfo GetResolveInfo() const override;
#if SOURCE_CONTROL_WITH_SLATE
	virtual FSlateIcon GetIcon() const override;
#endif //SOURCE_CONTROL_WITH_SLATE
	virtual FText GetDisplayName() const override;
	virtual FText GetDisplayTooltip() const override;
	virtual const FString& GetFilename() const override;
	virtual const FDateTime& GetTimeStamp() const override;
	virtual bool CanCheckIn() const override;
	virtual bool CanCheckout() const override;
	virtual bool IsCheckedOut() const override;
	virtual bool IsCheckedOutOther(FString* Who = nullptr) const override;
	virtual bool IsCheckedOutInOtherBranch(const FString& CurrentBranch = FString()) const override;
	virtual bool IsModifiedInOtherBranch(const FString& CurrentBranch = FString()) const override { return false; }
	virtual bool IsCheckedOutOrModifiedInOtherBranch(const FString& CurrentBranch = FString()) const override { return IsCheckedOutInOtherBranch(CurrentBranch) || IsModifiedInOtherBranch(CurrentBranch); }
	virtual TArray<FString> GetCheckedOutBranches() const override;
	virtual FString GetOtherUserBranchCheckedOuts() const override;
	virtual bool GetOtherBranchHeadModification(FString& HeadBranchOut, FString& ActionOut, int32& HeadChangeListOut) const override { return false; }
	virtual bool IsCurrent() const override;
	virtual bool IsSourceControlled() const override;
	virtual bool IsAdded() const override;
	virtual bool IsDeleted() const override;
	virtual bool IsIgnored() const override;
	virtual bool CanEdit() const override;
	virtual bool IsUnknown() const override;
	virtual bool IsModified() const override;
	virtual bool CanAdd() const override;
	virtual bool CanDelete() const override;
	virtual bool IsConflicted() const override;
	virtual bool CanRevert() const override;
			bool IsResolved() const;
			bool IsMerged() const;

public:
	/** History of the item, if any */
	TArray<TSharedRef<FLoreSourceControlRevision, ESPMode::ThreadSafe>> History;

	/** Filename on disk */
	FString Filename;

	/** If another user is working on this file exclusively, this contains their name / id. */
	FString OtherUserLocked;
	FString OtherUserLockedId;

	/** The timestamp of the last update */
	FDateTime TimeStamp;

	/** State of the working copy */
	ELoreState State;

	/** Conflict / Resolve state of the working copy */
	ELoreConflictState ConflictState;
	ELoreResolveState ResolveState;

	/** Is the file at the latest version? */
	bool bAtHead;

	/** Is the file locked by us? */
	bool bLocked;

	/** Is the file locked by someone else */
	bool bLockedByOther;

	/** Is the file one that requires exclusive checkout? */
	bool bExclusive;

	/** Is the file one that allows textual merging? */
	bool bMergeable;

	/** Is the file being merged in */
	bool bMerged;

	/** If the state contains extended information - internal use only */
	bool bExtended;
};