// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "LoreSourceControlState.h"
#include "LoreSourceControlModule.h"
#include "LoreSourceControlRevision.h"
#include "LoreSourceControlUtils.h"
#include "Styling/AppStyle.h"
#include "RevisionControlStyle/RevisionControlStyle.h"

#define LOCTEXT_NAMESPACE "LoreSourceControl.State"

int32 FLoreSourceControlState::GetHistorySize() const
{
	return History.Num();
}

TSharedPtr<class ISourceControlRevision, ESPMode::ThreadSafe> FLoreSourceControlState::GetHistoryItem(int32 HistoryIndex) const
{
	check(History.IsValidIndex(HistoryIndex));
	return History[HistoryIndex];
}

TSharedPtr<class ISourceControlRevision, ESPMode::ThreadSafe> FLoreSourceControlState::FindHistoryRevision(int32 RevisionNumber) const
{
	for (const auto& Revision : History)
	{
		if (Revision->GetRevisionNumber() == RevisionNumber)
		{
			return Revision;
		}
	}

	return nullptr;
}

TSharedPtr<class ISourceControlRevision, ESPMode::ThreadSafe> FLoreSourceControlState::FindHistoryRevision(const FString& InRevision) const
{
	for (const auto& Revision : History)
	{
		if (Revision->GetRevision() == InRevision)
		{
			return Revision;
		}
	}

	return nullptr;
}

TSharedPtr<class ISourceControlRevision, ESPMode::ThreadSafe> FLoreSourceControlState::GetCurrentRevision() const
{
	if (History.Num() == 0)
	{
		return nullptr;
	}

	FString RepositoryRoot = LoreSourceControlUtils::FindRepositoryRoot(Filename);
	if (RepositoryRoot.IsEmpty())
	{
		return nullptr;
	}

	uint64 SnapshotSequence = FLoreSourceControlModule::Get().GetClientInfo().GetLocalSnapshotSequence(RepositoryRoot);
	if (SnapshotSequence == 0)
	{
		return nullptr;
	}
	
	// Find the revision that's currently visible to the user by comparing the global snapshot sequence
	// to the history sequences that indicate in what sequences the asset was modified. Note that the
	// user may not be at the latest revision, in which case there could be history sequences that are
	// newer than the global snapshot sequence.
	// Note that history items in Lore are sorted by revision number in descending order.

	for (const auto& Revision : History)
	{
		uint32 HistorySequence = Revision->GetRevisionNumber();
		if (HistorySequence <= SnapshotSequence)
		{
			return Revision;
		}
	}

	return nullptr;
}

ISourceControlState::FResolveInfo FLoreSourceControlState::GetResolveInfo() const
{
	return FResolveInfo();
}

#if SOURCE_CONTROL_WITH_SLATE

FSlateIcon FLoreSourceControlState::GetIcon() const
{
	if (IsConflicted())
	{
		return FSlateIcon(FRevisionControlStyleManager::GetStyleSetName(), "RevisionControl.Conflicted");
	}
	else if (IsMerged())
	{
		return FSlateIcon(FRevisionControlStyleManager::GetStyleSetName(), "RevisionControl.Merged");
	}
	else if (!IsCurrent())
	{
		return FSlateIcon(FRevisionControlStyleManager::GetStyleSetName(), "RevisionControl.NotAtHeadRevision");
	}
	else if (IsCheckedOutOther())
	{
		return FSlateIcon(FRevisionControlStyleManager::GetStyleSetName(), "RevisionControl.CheckedOutByOtherUser");
	}
	else if (IsCheckedOutInOtherBranch())
	{
		return FSlateIcon(FRevisionControlStyleManager::GetStyleSetName(), "RevisionControl.CheckedOutByOtherUserOtherBranch", NAME_None, "RevisionControl.CheckedOutByOtherUserOtherBranchBadge");
	}
	else if (IsCheckedOut() && !IsAdded() && !IsDeleted())
	{
		return FSlateIcon(FRevisionControlStyleManager::GetStyleSetName(), "RevisionControl.CheckedOut");
	}
	else
	{
		switch (State)
		{
		case ELoreState::Modified:
			return FSlateIcon(FRevisionControlStyleManager::GetStyleSetName(), "RevisionControl.ModifiedLocally");
		case ELoreState::Added:
			return FSlateIcon(FRevisionControlStyleManager::GetStyleSetName(), "RevisionControl.OpenForAdd");
		case ELoreState::Deleted:
			return FSlateIcon(FRevisionControlStyleManager::GetStyleSetName(), "RevisionControl.MarkedForDelete");
		case ELoreState::Ignored:
			return FSlateIcon(FRevisionControlStyleManager::GetStyleSetName(), "RevisionControl.NotInDepot");
		case ELoreState::Unknown:
		case ELoreState::Unchanged:
		default:
			return FSlateIcon();
		}
	}
}

#endif //SOURCE_CONTROL_WITH_SLATE


FText FLoreSourceControlState::GetDisplayName() const
{
	if (IsConflicted())
	{
		return LOCTEXT("Conflicted", "Conflicted");
	}
	else if (IsMerged())
	{
		return LOCTEXT("Merged", "Merged");
	}
	else if (!IsCurrent())
	{
		return LOCTEXT("NotCurrent", "Not current");
	}
	else if (IsCheckedOutOther())
	{
		if (OtherUserLocked.IsEmpty())
		{
			return LOCTEXT("CheckedOutOtherWithoutName", "Checked out by someone else");
		}
		else
		{
			return FText::Format(LOCTEXT("CheckedOutOther", "Checked out by: {0}"), FText::FromString(OtherUserLocked));
		}
	}
	else if (IsCheckedOutInOtherBranch())
	{
		return FText::Format(LOCTEXT("CheckedOutOther", "Checked out by: {0}"), FText::FromString(GetOtherUserBranchCheckedOuts()));
	}
	else if (IsCheckedOut() && !IsAdded() && !IsDeleted())
	{
		return LOCTEXT("CheckedOut", "Checked out");
	}
	else
	{
		switch (State)
		{
		case ELoreState::Unknown:
			return LOCTEXT("Unknown", "Unknown");
		case ELoreState::Unchanged:
			return LOCTEXT("Unchanged", "Unchanged");
		case ELoreState::Added:
			return LOCTEXT("Added", "Added");
		case ELoreState::Deleted:
			return LOCTEXT("Deleted", "Deleted");
		case ELoreState::Modified:
			return LOCTEXT("Modified", "Modified");
		case ELoreState::Ignored:
			return LOCTEXT("Ignored", "Ignored");
		}
	}

	return FText();
}

FText FLoreSourceControlState::GetDisplayTooltip() const
{
	if (IsConflicted())
	{
		return LOCTEXT("Conflicted_Tooltip", "Item has local changes that need to be resolved with changes submitted to revision control");
	}
	else if (IsMerged())
	{
		return LOCTEXT("Merged_Tooltip", "Item has merged changes");
	}
	else if (!IsCurrent())
	{
		return LOCTEXT("NotCurrent_Tooltip", "Item not at the head revision");
	}
	else if (IsCheckedOutOther())
	{
		if (OtherUserLocked.IsEmpty())
		{
			return LOCTEXT("CheckedOutOtherWithoutName_Tooltip", "Checked out by someone else");
		}
		else
		{
			return FText::Format(LOCTEXT("CheckedOutOther_Tooltip", "Checked out by: {0}"), FText::FromString(OtherUserLocked));
		}
	}
	else if (IsCheckedOutInOtherBranch())
	{
		return FText::Format(LOCTEXT("CheckedOutOther_Tooltip", "Checked out by: {0}"), FText::FromString(GetOtherUserBranchCheckedOuts()));
	}
	else if (IsCheckedOut() && !IsAdded() && !IsDeleted())
	{
		return LOCTEXT("CheckedOut_Tooltip", "Item checked out");
	}
	else
	{
		switch (State)
		{
		case ELoreState::Unknown:
			return LOCTEXT("Unknown_Tooltip", "Item status unknown in revision control");
		case ELoreState::Unchanged:
			return LOCTEXT("Pristine_Tooltip", "Item has not been modified");
		case ELoreState::Added:
			return LOCTEXT("Added_Tooltip", "Item added to revision control");
		case ELoreState::Deleted:
			return LOCTEXT("Deleted_Tooltip", "Item marked for deletion from revision control");
		case ELoreState::Modified:
			return LOCTEXT("Modified_Tooltip", "Item has been modified");
		case ELoreState::Ignored:
			return LOCTEXT("Ignored_Tooltip", "Item ignored by revision control");
		}
	}

	return FText();
}

const FString& FLoreSourceControlState::GetFilename() const
{
	return Filename;
}

const FDateTime& FLoreSourceControlState::GetTimeStamp() const
{
	return TimeStamp;
}

// Deleted and Missing assets cannot appear in the Content Browser, but the do in the Submit files to Source Control window!
bool FLoreSourceControlState::CanCheckIn() const
{
	if (IsAdded() || IsDeleted() || IsModified() || IsConflicted() || IsMerged())
	{
		return true;
	}

	return false;
}

bool FLoreSourceControlState::CanCheckout() const
{
	if (bExclusive)
	{
		if (!IsCurrent())
		{
			// To checkout an exclusive file, it must be at the head revision.
			// For non exclusive files, we don't care about this as users can perform a textual merge.
			return false;
		}

		if (IsCheckedOutOther(nullptr))
		{
			// To checkout an exclusive file, it must not be checked out by someone else as the lock
			// will prevent that operation from succeeding.
			return false;
		}
	}

	return IsSourceControlled() && !IsAdded() && !IsCheckedOut();
}

bool FLoreSourceControlState::IsCheckedOut() const
{
	return bLocked;
}

bool FLoreSourceControlState::IsCheckedOutOther(FString* Who) const
{
	if (bLocked)
	{
		return false;
	}
	else
	{
		if (Who != nullptr)
		{
			*Who = OtherUserLocked;
		}
		return bLockedByOther;
	}
}

bool FLoreSourceControlState::IsCheckedOutInOtherBranch(const FString& CurrentBranch /* = FString() */) const
{
	return false;
}

TArray<FString> FLoreSourceControlState::GetCheckedOutBranches() const
{
	return TArray<FString>();
}

FString FLoreSourceControlState::GetOtherUserBranchCheckedOuts() const
{
	return FString();
}

// If the file is not under source control, this returns 'true'.
bool FLoreSourceControlState::IsCurrent() const
{
	return bAtHead || !IsSourceControlled() || IsIgnored();
}

bool FLoreSourceControlState::IsSourceControlled() const
{
	return State != ELoreState::Ignored && State != ELoreState::Unknown;
}

bool FLoreSourceControlState::IsAdded() const
{
	return State == ELoreState::Added;
}

bool FLoreSourceControlState::IsDeleted() const
{
	return State == ELoreState::Deleted;
}

bool FLoreSourceControlState::IsIgnored() const
{
	return State == ELoreState::Ignored;
}

bool FLoreSourceControlState::CanEdit() const
{
	if (IsCheckedOut())
	{
		return true;
	}

	if (State == ELoreState::Added)
	{
		return true;
	}

	return false;
}

bool FLoreSourceControlState::CanDelete() const
{
	return !IsCheckedOutOther() && IsSourceControlled() && IsCurrent();
}

bool FLoreSourceControlState::IsUnknown() const
{
	return State == ELoreState::Unknown;
}

bool FLoreSourceControlState::IsModified() const
{
	// Warning: for Perforce, a checked-out file is locked for modification (whereas with Lore all tracked files are checked-out),
	// so for a clean "check-in" (commit) checked-out files unmodified should be removed from the changeset (the index)
	// http://stackoverflow.com/questions/12357971/what-does-revert-unchanged-files-mean-in-perforce
	//
	// Thus, before check-in UE Editor call RevertUnchangedFiles() in PromptForCheckin() and CheckinFiles().
	//
	// So here we must take care to enumerate all states that need to be commited,
	// all other will be discarded :
	//  - Unknown
	//  - Unchanged
	//  - Ignored
	return State == ELoreState::Added
		|| State == ELoreState::Deleted
		|| State == ELoreState::Modified;
}

bool FLoreSourceControlState::CanAdd() const
{
	return false; // All new files under the project root are considered 'Added' automatically.
}

bool FLoreSourceControlState::IsConflicted() const
{
	return (ConflictState == ELoreConflictState::Conflict) || (ConflictState == ELoreConflictState::Resolved);
}

bool FLoreSourceControlState::CanRevert() const
{
	if (IsConflicted() || IsMerged())
	{
		return false;
	}

	if (IsAdded())
	{
		return true;
	}

	if (IsCheckedOut())
	{
		return true;
	}

	return IsModified();
}

bool FLoreSourceControlState::IsResolved() const
{
	return (ConflictState == ELoreConflictState::Resolved);
}

bool FLoreSourceControlState::IsMerged() const
{
	return bMerged;
}

#undef LOCTEXT_NAMESPACE
