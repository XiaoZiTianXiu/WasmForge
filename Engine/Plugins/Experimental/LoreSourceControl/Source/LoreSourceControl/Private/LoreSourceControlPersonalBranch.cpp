// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "LoreSourceControlPersonalBranch.h"
#include "LoreSourceControlGuidCache.h"
#include "LoreSourceControlCached.h"
#include "LoreSourceControlUtils.h"
#include "LoreSourceControlTasks.h"
#include "LoreSourceControlAPI.h"
#include "LoreSourceControlMetadata.h"
#include "LoreSourceControlModule.h"
#include "ISourceControlModule.h"
#include "HAL/FileManager.h"
#include "Misc/Guid.h"
#include "Tasks/Task.h"

#define LOCTEXT_NAMESPACE "LoreSourceControl"

namespace Helpers
{

bool GetBranchInformation(const FString& InRepositoryRoot, FString& OutBranchId, FString& OutBranchName, FString& OutBranchCategory, TArray<FString>& OutMessages, TArray<FString>& OutWarnings, TArray<FString>& OutErrors)
{
	OutBranchId = LoreSourceControlCached::GetBranchId(InRepositoryRoot);
	OutBranchName = LoreSourceControlCached::GetBranchName(InRepositoryRoot);
	OutBranchCategory = LoreSourceControlCached::GetBranchCategory(InRepositoryRoot);

	if (OutBranchId.IsEmpty() || OutBranchName.IsEmpty())
	{
		const FText Warning = FText::Format(
			LOCTEXT("AutoSave_BranchState", "The Lore project branch state was not found in the cache for '{0}'."), FText::FromString(InRepositoryRoot)
		);
		OutWarnings.Add(Warning.ToString());
	}

	return !OutBranchId.IsEmpty() && !OutBranchName.IsEmpty();
}

/** Finds a local, non-archived personal branch of the given user, created from InParentId at InBranchPointId, whose first revision mirrors InMirrorRevision. */
FLoreSourceControlBranchPtr FindMatchingPersonalBranch(
	const FString& InRepositoryRoot,
	const FString& InParentId,
	const FString& InBranchPointId,
	const FString& InUserId,
	const FString& InMirrorRevision,
	TArray<FString>& OutMessages,
	TArray<FString>& OutWarnings,
	TArray<FString>& OutErrors)
{
	auto FindFirstRevisionOnBranch = 
		[&InRepositoryRoot, &OutMessages, &OutWarnings, &OutErrors](const FLoreSourceControlBranch& InBranch) -> FString
		{
			const int32 BatchSize = 256;

			FString RevisionNext = InBranch.HeadLocal;
			while (!RevisionNext.IsEmpty() && RevisionNext != InBranch.BranchPoint)
			{
				// Lore rejects a branch together with a revision, and the revision alone determines the history walked.
				TArray<FLoreSourceControlSnapshotRef> Revisions;
				if (!LoreSourceControlAPI::RunRevisionHistory(InRepositoryRoot, FString(), RevisionNext, BatchSize, 0, TArray<FString>{ TEXT("--local") }, OutMessages, OutWarnings, OutErrors, Revisions) || Revisions.Num() == 0)
				{
					break;
				}

				for (const FLoreSourceControlSnapshotRef& Revision : Revisions)
				{
					if (Revision->ParentIdSelf == InBranch.BranchPoint)
					{
						return Revision->Id;
					}
				}

				RevisionNext = Revisions.Last()->ParentIdSelf;
			}

			return FString();
		};

	// Query the list of local branches - don't query *all* branches because of performance reasons.
	TArray<FLoreSourceControlBranchRef> Branches;
	if (!LoreSourceControlAPI::RunBranchList(InRepositoryRoot, TArray<FString>{ TEXT("--local") }, OutMessages, OutWarnings, OutErrors, Branches))
	{
		return nullptr;
	}

	for (const FLoreSourceControlBranchRef& Branch : Branches)
	{
		const bool bIsCandidate = (Branch->Category == ID_BranchCategory_Personal)
			&& (Branch->CreatedById == InUserId)			// Same user.
			&& (Branch->Parent == InParentId)				// Same parent branch.
			&& (Branch->BranchPoint == InBranchPointId);	// Same branch point.
		if (!bIsCandidate)
		{
			continue;
		}

		// Is there a first revision on the branch?
		const FString FirstRevision = FindFirstRevisionOnBranch(*Branch);
		if (FirstRevision.IsEmpty())
		{
			continue;
		}

		// Is the first revision mirrored from the one we're looking for?
		FString MirroredRevision;
		if (LoreSourceControlAPI::RunRevisionMetadataGet(InRepositoryRoot, FirstRevision, ID_Metadata_MirroredRevision, TArray<FString>(), OutMessages, OutWarnings, OutErrors, MirroredRevision))
		{
			if (MirroredRevision == InMirrorRevision)
			{
				// Make sure the branch information is cached before re-using the branch, and skip it if archived.
				FLoreSourceControlBranchPtr BranchDescription;
				if (LoreSourceControlAPI::RunBranchInfo(InRepositoryRoot, Branch->Id, OutMessages, OutWarnings, OutErrors, BranchDescription) && !BranchDescription->bDeletedRemote)
				{
					return Branch;
				}
			}
		}
	}

	return nullptr;
}

}


namespace LoreSourceControlPersonalBranch
{

bool IsActive(const FString& InRepositoryRoot)
{
	const FString& BranchCategory = LoreSourceControlCached::GetBranchCategory(InRepositoryRoot);
	return (BranchCategory == ID_BranchCategory_Personal);
}

bool IsCommitAllowed(
	const FString& InRepositoryRoot,
	TArray<FString>& OutMessages,
	TArray<FString>& OutWarnings,
	TArray<FString>& OutErrors)
{
	using namespace Helpers;

	FString BranchId;
	FString BranchName;
	FString BranchCategory;
	if (!GetBranchInformation(InRepositoryRoot, BranchId, BranchName, BranchCategory, OutMessages, OutWarnings, OutErrors))
	{
		return false;
	}

	// Ensure non-personal branch has a commit.
	// This avoids personal branches being created during project creation.

	if (BranchCategory != ID_BranchCategory_Personal)
	{
		const FString& BranchHeadIdLocal = LoreSourceControlCached::GetBranchHeadIdLocal(InRepositoryRoot);
		if (BranchHeadIdLocal == FString())
		{
			return false;
		}
	}

	// Ensure no conflicts are left to resolve on a personal branch.

	if (BranchCategory == ID_BranchCategory_Personal)
	{
		const int32 NumConflicts = FLoreSourceControlModule::Get().GetProvider().GetNumConflictsRemaining(); // Thread-safety?
		if (NumConflicts > 0)
		{
			return false;
		}
	}
	
	return true;
}

bool Verify(
	const FString& InRepositoryRoot,
	TArray<FString>& OutMessages,
	TArray<FString>& OutWarnings,
	TArray<FString>& OutErrors)
{
	using namespace Helpers;

	FString BranchId;
	FString BranchName;
	FString BranchCategory;
	if (!GetBranchInformation(InRepositoryRoot, BranchId, BranchName, BranchCategory, OutMessages, OutWarnings, OutErrors))
	{
		return false;
	}

	// Ensure personal branch is owned by current user.
	if (BranchCategory == ID_BranchCategory_Personal)
	{
		const FText DefaultUser = LOCTEXT("DefaultUser", "[Unknown user]");
		const FString CurrentUserId = LoreSourceControlCached::GetUserId();
		const FString CurrentUserName = LoreSourceControlCached::GetUserName();
		const FString BranchCreatorUserId = LoreSourceControlCached::GetBranchCreator(InRepositoryRoot, BranchId);
		const FString BranchCreatorUserName = FLoreSourceControlModule::Get().GetGuidCache().Get(BranchCreatorUserId, DefaultUser.ToString());
		if (BranchCreatorUserId != CurrentUserId && BranchCreatorUserId != FString())
		{
			const FText Error = FText::Format(
				LOCTEXT("AutoSave_BranchOwned", "The Lore project is not usable right now.\nThere are local changes from '{0}' that have not been checked in.\nTo resolve this, please open the project as '{0}' and either CHECK IN CHANGES or REVERT ALL."), FText::FromString(BranchCreatorUserName)
			);
			OutErrors.Add(Error.ToString());
			return false;
		}
	}

	return true;
}

bool CreatePersonalBranch(
	const FString& InRepositoryRoot,
	TArray<FString>& OutMessages,
	TArray<FString>& OutWarnings,
	TArray<FString>& OutErrors)
{
	using namespace Helpers;

	// NOTE:
	// Make sure branch / status info is up to date prior!

	FString BranchId;
	FString BranchName;
	FString BranchCategory;
	if (!GetBranchInformation(InRepositoryRoot, BranchId, BranchName, BranchCategory, OutMessages, OutWarnings, OutErrors))
	{
		return false;
	}

	// Ensure personal branch is active.
	// If not, create one.
	if (BranchCategory != ID_BranchCategory_Personal)
	{
		const FString NewBranchName = BranchName + TEXT("-") + FGuid::NewGuid().ToString(EGuidFormats::DigitsLower);
		if (!LoreSourceControlAPI::RunBranchCreate(InRepositoryRoot, NewBranchName, ID_BranchCategory_Personal, TArray<FString>(), OutMessages, OutWarnings, OutErrors))
		{
			return false;
		}

		if (!LoreSourceControlAPI::RunBranchPush(InRepositoryRoot, TArray<FString>(), OutMessages, OutWarnings, OutErrors))
		{
			// Not fatal - used solely to trigger Nexus events.
		}

		BranchId = LoreSourceControlCached::GetBranchId(InRepositoryRoot);
		BranchName = LoreSourceControlCached::GetBranchName(InRepositoryRoot);
		BranchCategory = LoreSourceControlCached::GetBranchCategory(InRepositoryRoot, BranchId);
		verify(BranchId != FString());
		verify(BranchName != FString());
		verify(BranchCategory == ID_BranchCategory_Personal);

		UE_LOGF(LogSourceControl, Log, "Created personal branch %ls (%ls).", *BranchName, *BranchId);
	}

	return true;
}

bool Ensure(
	const FString& InRepositoryRoot,
	TArray<FString>& OutMessages,
	TArray<FString>& OutWarnings,
	TArray<FString>& OutErrors)
{
	using namespace Helpers;

	if (!CreatePersonalBranch(InRepositoryRoot, OutMessages, OutWarnings, OutErrors))
	{
		return false;
	}

	return true;
}

bool Commit(
	const FString& InRepositoryRoot,
	const FString& InMessage,
	const TArray<FString>& InParameters,
	const TArray<FString>& InFiles,
	const TArray<FString>& InDirectories,
	const TArray<FString>& InMetadataKeys,
	const TArray<FString>& InMetadataValues,
	TArray<FString>& OutMessages,
	TArray<FString>& OutWarnings,
	TArray<FString>& OutErrors,
	TSet<FString>& OutAffectedFiles)
{
	using namespace Helpers;

	TArray<FString> DummyMessages;
	TArray<FString> DummyWarnings;
	TArray<FString> DummyErrors;

	// Guard.
	const bool bForce = InParameters.Contains(TEXT("--force"));
	if (InFiles.Num() == 0 && InDirectories.Num() == 0 && !bForce)
	{
		return true;
	}

	// Stage files.
	if (InFiles.Num() > 0)
	{
		if (!LoreSourceControlAPI::RunFileStage(InRepositoryRoot, TArray<FString>(), InFiles, DummyMessages, DummyWarnings, DummyErrors, OutAffectedFiles))
		{
			const FString ErrorCaseMismatch = TEXT("A name case mismatch was detected"); // LoreLib constant.
			if (DummyErrors.Contains(ErrorCaseMismatch))
			{
				// Make sure to record this activity.
				const FText Warning = LOCTEXT("LoreProjectEncounteredCasing", "The Lore project contains unexpected casing changes. Fixing...");
				OutWarnings.Add(Warning.ToString());

				// We do not know exactly what file needs to be renamed or what component of the file.
				// It could be a directory, in which case we need to ensure none of the files in the directory are locked.
				// Unlock all packages!
				TSet<FString> Roots;
				for (const FString& File : InFiles)
				{
					const FString Root = LoreSourceControlUtils::FindRepositoryRoot(File);
					if (Root.Len() > 0)
					{
						Roots.Add(Root);
					}
				}

				TArray<FString> FilesToUnlock;
				for (const FString& Root : Roots)
				{
					FPackageName::FindPackagesInDirectory(FilesToUnlock, Root);
				}

				LoreSourceControlUtils::UnlinkPackagesOnMainThread(FilesToUnlock);

				// Retry with --keep so the files on disk are brought in sync with the revision state.
				if (!LoreSourceControlAPI::RunFileStage(InRepositoryRoot, TArray<FString>{ TEXT("--keep") }, InFiles, OutMessages, OutWarnings, OutErrors, OutAffectedFiles))
				{
					return false;
				}

				// Ensure state gets refreshed on these files.
				OutAffectedFiles.Append(InFiles);
			}
			else
			{
				// Failed for a reason we can't handle.
				Swap(OutMessages, DummyMessages);
				Swap(OutWarnings, DummyWarnings);
				Swap(OutErrors, DummyErrors);
				return false;
			}
		}
	}

	// Stage directories.
	if (InDirectories.Num() > 0)
	{
		// Use the --force flag to avoid errors on paths that no longer exist on disk and no longer exist in the merkle tree.
		TSet<FString> DummyFiles;
		if (!LoreSourceControlAPI::RunFileStage(InRepositoryRoot, TArray<FString>{ TEXT("--force") }, InDirectories, OutMessages, OutWarnings, OutErrors, DummyFiles))
		{
			return false;
		}
	}

	// File Metadata.
	if (InFiles.Num() > 0)
	{
		TArray<FString> MetaFiles;
		TArray<FString> AssetNames;
		TArray<FString> AssetClasses;
		TArray<FString> MetaJsonPaths;
		TArray<FString> ThumbnailPaths;

		{
			double TimeStarted = FPlatformTime::Seconds();

			LoreSourceControlMetadata::ExtractMetadata(InFiles, MetaFiles, AssetNames, AssetClasses, MetaJsonPaths, ThumbnailPaths, DummyMessages, DummyWarnings, DummyErrors);

			double TimeTaken = FPlatformTime::Seconds() - TimeStarted;

			UE_CLOGF(TimeTaken > 1.f, LogSourceControl, Log, "ExtractMetadata on %d file(s) took %.2fs.", InFiles.Num(), TimeTaken);
		}

		if (MetaFiles.Num() > 0)
		{
			LoreSourceControlAPI::RunFileMetadataSet(InRepositoryRoot, TArray<FString>(), MetaFiles, AssetNames, AssetClasses, MetaJsonPaths, ThumbnailPaths, DummyMessages, DummyWarnings, DummyErrors);
		}
	}

	// Revision Metadata.
	{
		TArray<FString> Keys = InMetadataKeys;
		TArray<FString> Values = InMetadataValues;

		const FString& CompatibilityVersion = FLoreSourceControlModule::Get().GetCompatibilityVersion();
		if (CompatibilityVersion.Len() > 0)
		{
			Keys.Emplace(ID_Metadata_CompatibilityVersion);
			Values.Emplace(CompatibilityVersion);
		}

		if (Keys.Num() > 0 && Values.Num() > 0)
		{
			LoreSourceControlAPI::RunRevisionMetadataSet(InRepositoryRoot, TArray<FString>(), Keys, Values, OutMessages, OutWarnings, OutErrors);
		}
	}

	// Commit using --force.
	// We use --force so that we do not have to deal with any branch divergence on the personal branch.
	TArray<FString> Parameters(InParameters);
	Parameters.Emplace(TEXT("--force")); 

	if (!LoreSourceControlAPI::RunRevisionCommit(InRepositoryRoot, InMessage, Parameters, OutMessages, OutWarnings, OutErrors, OutAffectedFiles))
	{
		return false;
	}

	if (InDirectories.Num() > 0)
	{
		UE_LOGF(LogSourceControl, Log, "Backed up %d file(s) and %d directories(s) on personal branch.", InFiles.Num(), InDirectories.Num());
	}
	else
	{
		UE_LOGF(LogSourceControl, Log, "Backed up %d file(s) on personal branch.", InFiles.Num());
	}

	return true;
}

bool CommitOnMainBranch(
	const FString& InRepositoryRoot,
	const FString& InMessage,
	const TArray<FString>& InParameters,
	const TArray<FString>& InFiles,
	const TArray<FString>& InDirectories,
	const TArray<FString>& InMetadataKeys,
	const TArray<FString>& InMetadataValues,
	TArray<FString>& OutMessages,
	TArray<FString>& OutWarnings,
	TArray<FString>& OutErrors,
	TSet<FString>& OutAffectedFiles)
{
	// Task output.
	struct FCommitOutput
	{
		bool Result;

		TArray<FString> Messages;
		TArray<FString> Warnings;
		TArray<FString> Errors;

		TSet<FString> AffectedFiles;
	};

	FCommitOutput Output;
	
	LoreSourceControlTasks::ExecuteOnGameThreadAndWait(UE_SOURCE_LOCATION,
		[&InRepositoryRoot, &InMessage, &InParameters, &InFiles, &InDirectories, &InMetadataKeys, &InMetadataValues, &Output]()
		{
			Output.Result = Commit(InRepositoryRoot, InMessage, InParameters, InFiles, InDirectories, InMetadataKeys, InMetadataValues, Output.Messages, Output.Warnings, Output.Errors, Output.AffectedFiles);
		}
	);

	OutMessages.Append(Output.Messages);
	OutWarnings.Append(Output.Warnings);
	OutErrors.Append(Output.Errors);
	OutAffectedFiles.Append(Output.AffectedFiles);
	return Output.Result;
}

bool CommitImpl(
	const FString& InRepositoryRoot,
	const FString& InMessage,
	const TArray<FString>& InParameters,
	const TArray<FString>& InFiles,
	const TArray<FString>& InDirectories,
	const TArray<FString>& InMetadataKeys,
	const TArray<FString>& InMetadataValues,
	TArray<FString>& OutMessages,
	TArray<FString>& OutWarnings,
	TArray<FString>& OutErrors,
	TSet<FString>& OutAffectedFiles)
{
	using namespace Helpers;

	const bool bAsync = InParameters.Contains(TEXT("--async"));
	const bool bCreate = InParameters.Contains(TEXT("--create"));
	const bool bPrune = InParameters.Contains(TEXT("--prune"));
	const bool bTrack = InParameters.Contains(TEXT("--track"));
	const bool bForce = InParameters.Contains(TEXT("--force"));

	// Find which files of those given can be committed.
	TSet<FString> Files;
	if (!LoreSourceControlAPI::RunRepositoryStatusLite(InRepositoryRoot, InFiles, OutMessages, OutWarnings, OutErrors, Files))
	{
		return false;
	}

	TSet<FString> Directories(InDirectories);
	if (Directories.Num() > 0)
	{
		TSet<FString> DirectoriesToPrune;
		TSet<FString> DirectoriesToTrack;

		if (bPrune && !bAsync)
		{
			TSet<FString> DirectoriesNoPrune;
			DirectoriesNoPrune.Emplace(InRepositoryRoot);
			DirectoriesNoPrune.Emplace(FPaths::Combine(InRepositoryRoot, TEXT("Content")));
			DirectoriesNoPrune.Emplace(FPaths::Combine(InRepositoryRoot, TEXT("Content"), TEXT("__ExternalActors__")));
			DirectoriesNoPrune.Emplace(FPaths::Combine(InRepositoryRoot, TEXT("Content"), TEXT("__ExternalObjects__")));
			DirectoriesNoPrune.Emplace(FPaths::Combine(InRepositoryRoot, TEXT("References")));
			DirectoriesNoPrune.Emplace(FPaths::Combine(InRepositoryRoot, TEXT("Resources")));

			for (const FString& Directory : Directories)
			{
				const bool bAllowPrune = !DirectoriesNoPrune.Contains(Directory);
				const bool bNeedsPrune = !FPaths::DirectoryExists(Directory);
				if (bAllowPrune && bNeedsPrune)
				{
					DirectoriesToPrune.Emplace(Directory);
				}
			}

			for (const FString& Directory : DirectoriesToPrune)
			{
				FString DirectoryRelative = Directory;
				if (FPaths::MakePathRelativeTo(DirectoryRelative, *(InRepositoryRoot / TEXT(""))))
				{
					const FText Message = FText::Format(
						LOCTEXT("LorePruneEmptyDirectory", "Pruning deleted directory '{0}'."), FText::FromString(DirectoryRelative)
					);
					OutMessages.Add(Message.ToString());
				}
			}
		}

		if (bTrack && !bAsync)
		{
			TSet<FString> DirectoriesNoTrack;

			auto IsDirectoryAllowed = [DirectoriesNoTrack](const FString& InDirectory) -> bool
				{
					for (const FString& DirectoryNoTrack : DirectoriesNoTrack)
					{
						if (FPaths::IsSamePath(InDirectory, DirectoryNoTrack) || FPaths::IsUnderDirectory(InDirectory, DirectoryNoTrack))
						{
							return false;
						}
					}
					return true;
				};

			auto IsDirectoryEmpty = [](const FString& InDirectory) -> bool
				{
					const FString Wildcard = InDirectory / TEXT("*");

					TArray<FString> FoundFilesOrDirectories;
					IFileManager::Get().FindFiles(FoundFilesOrDirectories, *Wildcard, true, true);
					return FoundFilesOrDirectories.Num() == 0;
				};

			for (const FString& Directory : Directories)
			{
				const bool bAllowTrack = IsDirectoryAllowed(Directory);
				const bool bNeedsTrack = FPaths::DirectoryExists(Directory) && IsDirectoryEmpty(Directory);
				if (bAllowTrack && bNeedsTrack)
				{
					DirectoriesToTrack.Emplace(Directory);
				}
			}

			for (const FString& Directory : DirectoriesToTrack)
			{
				FString DirectoryRelative = Directory;
				if (FPaths::MakePathRelativeTo(DirectoryRelative, *(InRepositoryRoot / TEXT(""))))
				{
					const FText Message = FText::Format(
						LOCTEXT("LoreTrackEmptyDirectory", "Tracking empty directory '{0}'."), FText::FromString(DirectoryRelative)
					);
					OutMessages.Add(Message.ToString());
				}
			}
		}

		Directories.Empty();
		Directories.Append(DirectoriesToPrune);
		Directories.Append(DirectoriesToTrack);
	}

	auto FormatMessage =
		[](const FString& InMessage, int32 Count) -> FString
		{
			FFormatNamedArguments Args;
			Args.Add(TEXT("Count"), FText::AsNumber(Count));
			return FText::Format(FText::FromString(InMessage), Args).ToString();
		};

	const bool bFilesToCommit = Files.Num() > 0;
	const bool bDirectoriesToCommit = Directories.Num() > 0;
	if (bCreate || bFilesToCommit || bDirectoriesToCommit)
	{
		if (!CreatePersonalBranch(InRepositoryRoot, OutMessages, OutWarnings, OutErrors))
		{
			return false;
		}

		if (!Verify(InRepositoryRoot, OutMessages, OutWarnings, OutErrors))
		{
			return false;
		}

		// If the user starts making changes after loading an older backup, restore the current
		// revision to the head of the personal branch and save any changes as a separate commit
		// on top of that.
		const uint64 RevisionNumberCurrent = LoreSourceControlCached::GetRevisionNumber(
			LoreSourceControlCached::GetCurrentRevisionId(InRepositoryRoot)
		);
		const uint64 RevisionNumberHeadRemote = LoreSourceControlCached::GetRevisionNumber(
			LoreSourceControlCached::GetBranchHeadIdRemote(InRepositoryRoot)
		);
		if (RevisionNumberCurrent < RevisionNumberHeadRemote)
		{
			const FText Message = LoreSourceControlTexts::GetAutoRestoreMessage(RevisionNumberCurrent);
			if (!LoreSourceControlAPI::RunRevisionRestore(InRepositoryRoot, Message.ToString(), TArray<FString>{ TEXT("--force") }, OutMessages, OutWarnings, OutErrors, OutAffectedFiles))
			{
				return false;
			}
		}

		// Build the commit parameters.
		const TArray<FString> Parameters = bForce
			? TArray<FString>{ TEXT("--local"), TEXT("--force") }
			: TArray<FString>{ TEXT("--local") };

		if (bAsync)
		{
			// Package files are guarded against conflicting I/O operations using the PreSavePackageWithContextEvent delegate.
			// However, other files could still be written by the editor. To avoid conflicts and partially submitted data,
			// we do a separate commit for those on the main thread.

			TArray<FString> FilesToCommitAsync;
			TArray<FString> FilesToCommitMainThread;
			FilesToCommitAsync.Reserve(Files.Num());
			FilesToCommitMainThread.Reserve(Files.Num());

			for (const FString& File : Files)
			{
				if (FPackageName::IsPackageFilename(File))
				{
					FilesToCommitAsync.Emplace(File);
				}
				else
				{
					FilesToCommitMainThread.Emplace(File);
				}
			}

			if (FilesToCommitAsync.Num() > 0 && FilesToCommitMainThread.Num() > 0)
			{
				if (!LoreSourceControlAPI::RunFileUnstage(InRepositoryRoot, TArray<FString>(), FilesToCommitMainThread, OutMessages, OutWarnings, OutErrors, OutAffectedFiles))
				{
					return false;
				}
			}

			if (FilesToCommitAsync.Num() > 0)
			{
				if (!Commit(InRepositoryRoot, FormatMessage(InMessage, FilesToCommitAsync.Num()), Parameters, FilesToCommitAsync, TArray<FString>(), InMetadataKeys, InMetadataValues, OutMessages, OutWarnings, OutErrors, OutAffectedFiles))
				{
					return false;
				}
			}

			if (FilesToCommitMainThread.Num() > 0)
			{
				if (!CommitOnMainBranch(InRepositoryRoot, FormatMessage(InMessage, FilesToCommitMainThread.Num()), Parameters, FilesToCommitMainThread, TArray<FString>(), InMetadataKeys, InMetadataValues, OutMessages, OutWarnings, OutErrors, OutAffectedFiles))
				{
					return false;
				}
			}
		}
		else
		{
			if (!Commit(InRepositoryRoot, FormatMessage(InMessage, Files.Num()), Parameters, Files.Array(), Directories.Array(), InMetadataKeys, InMetadataValues, OutMessages, OutWarnings, OutErrors, OutAffectedFiles))
			{
				return false;
			}
		}
	}

	OutAffectedFiles.Append(Files);
	return true;
}

bool AutoCommit(
	const FString& InRepositoryRoot,
	const FString& InMessage,
	const TArray<FString>& InParameters,
	const TArray<FString>& InFiles,
	const TArray<FString>& InDirectories,
	const TArray<FString>& InMetadataKeys,
	const TArray<FString>& InMetadataValues,
	TArray<FString>& OutMessages,
	TArray<FString>& OutWarnings,
	TArray<FString>& OutErrors,
	TSet<FString>& OutAffectedFiles)
{
	TArray<FString> Parameters(InParameters);
	Parameters.Add(TEXT("--create"));

	return CommitImpl(InRepositoryRoot, InMessage, Parameters, InFiles, InDirectories, InMetadataKeys, InMetadataValues, OutMessages, OutWarnings, OutErrors, OutAffectedFiles);
}

bool OptionalCommit(
	const FString& InRepositoryRoot,
	const FString& InMessage,
	const TArray<FString>& InParameters,
	const TArray<FString>& InFiles,
	const TArray<FString>& InDirectories,
	const TArray<FString>& InMetadataKeys,
	const TArray<FString>& InMetadataValues,
	TArray<FString>& OutMessages,
	TArray<FString>& OutWarnings,
	TArray<FString>& OutErrors,
	TSet<FString>& OutAffectedFiles)
{
	return CommitImpl(InRepositoryRoot, InMessage, InParameters, InFiles, InDirectories, InMetadataKeys, InMetadataValues, OutMessages, OutWarnings, OutErrors, OutAffectedFiles);
}

bool Switch(
	const FString& InRepositoryRoot,
	const FString& InBranch,
	const FString& InRevision,
	const TArray<FString>& InParameters,
	TArray<FString>& OutMessages,
	TArray<FString>& OutWarnings,
	TArray<FString>& OutErrors,
	TSet<FString>& OutAffectedFiles)
{
	FLoreSourceControlBranchPtr BranchDescription;
	if (!LoreSourceControlAPI::RunBranchInfo(InRepositoryRoot, InBranch, OutMessages, OutWarnings, OutErrors, BranchDescription))
	{
		return false;
	}

	const FString BranchId = LoreSourceControlCached::GetBranchId(InRepositoryRoot);
	const FString RevisionId = LoreSourceControlCached::GetCurrentRevisionId(InRepositoryRoot);
	if (BranchId != BranchDescription->Id)
	{
		if (!LoreSourceControlAPI::RunBranchSwitch(InRepositoryRoot, BranchDescription->Id, InRevision, InParameters, OutMessages, OutWarnings, OutErrors, OutAffectedFiles))
		{
			return false;
		}
	}
	else if (RevisionId != InRevision)
	{
		FString SyncedRevisionId;
		if (!LoreSourceControlAPI::RunRevisionSynchronize(InRepositoryRoot, InRevision, InParameters, OutMessages, OutWarnings, OutErrors, OutAffectedFiles, SyncedRevisionId))
		{
			return false;
		}
	}
	else if (InParameters.Contains(TEXT("--reset")))
	{
		// Already at the target, but the files on disk still need resetting (eg: after a bare clone).
		if (!LoreSourceControlAPI::RunFileReset(InRepositoryRoot, InParameters, TArray<FString>{ TEXT(".") }, OutMessages, OutWarnings, OutErrors, OutAffectedFiles))
		{
			return false;
		}
	}

	return true;
}

bool Mirror(
	const FString& InRepositoryRoot,
	const FString& InBranch,
	const FString& InRevision,
	const TArray<FString>& InParameters,
	TArray<FString>& OutMessages,
	TArray<FString>& OutWarnings,
	TArray<FString>& OutErrors,
	TSet<FString>& OutAffectedFiles)
{
	using namespace Helpers;

	const FString UserId = LoreSourceControlCached::GetUserId();

	FLoreSourceControlBranchPtr BranchDescription;
	if (!LoreSourceControlAPI::RunBranchInfo(InRepositoryRoot, InBranch, OutMessages, OutWarnings, OutErrors, BranchDescription))
	{
		return false;
	}

	const FLoreSourceControlBranchPtr MatchingBranch = FindMatchingPersonalBranch(InRepositoryRoot, BranchDescription->Parent, BranchDescription->BranchPoint, UserId, InRevision, OutMessages, OutWarnings, OutErrors);
	if (MatchingBranch.IsValid())
	{
		// Found existing personal branch we can continue working off.
		return Switch(InRepositoryRoot, MatchingBranch->Id, MatchingBranch->HeadLocal, InParameters, OutMessages, OutWarnings, OutErrors, OutAffectedFiles);
	}
	else
	{
		// Found no existing personal branch with a matching revision, so recreate it on a new personal branch.
		TArray<FString> Files;
		TArray<FString> Actions;
		if (!LoreSourceControlAPI::RunRevisionDiff(InRepositoryRoot, BranchDescription->BranchPoint, InRevision, TArray<FString>{ TEXT("--raw") }, OutMessages, OutWarnings, OutErrors, Files, Actions))
		{
			return false;
		}

		// Switch to the parent branch and the same branch point.
		const FString BranchId = LoreSourceControlCached::GetBranchId(InRepositoryRoot);
		const FString RevisionId = LoreSourceControlCached::GetCurrentRevisionId(InRepositoryRoot);
		if (BranchId != BranchDescription->Parent)
		{
			if (!LoreSourceControlAPI::RunBranchSwitch(InRepositoryRoot, BranchDescription->Parent, BranchDescription->BranchPoint, InParameters, OutMessages, OutWarnings, OutErrors, OutAffectedFiles))
			{
				return false;
			}
		}
		else if (RevisionId != BranchDescription->BranchPoint)
		{
			FString SyncedRevisionId;
			if (!LoreSourceControlAPI::RunRevisionSynchronize(InRepositoryRoot, BranchDescription->BranchPoint, InParameters, OutMessages, OutWarnings, OutErrors, OutAffectedFiles, SyncedRevisionId))
			{
				return false;
			}
		}
		else if (InParameters.Contains(TEXT("--reset")))
		{
			// Already at the branch point, but the files on disk still need resetting (eg: after a bare clone).
			if (!LoreSourceControlAPI::RunFileReset(InRepositoryRoot, InParameters, TArray<FString>{ TEXT(".") }, OutMessages, OutWarnings, OutErrors, OutAffectedFiles))
			{
				return false;
			}
		}

		// Create a new personal branch from there that you own.
		if (!CreatePersonalBranch(InRepositoryRoot, OutMessages, OutWarnings, OutErrors))
		{
			return false;
		}

		// Mirror the revision state onto it.
		int32 NumFailedDeletes = 0;
		int32 NumFailedWrites = 0;

		for (int32 Index = 0; Index < Files.Num(); ++Index)
		{
			const FString& File = Files[Index];

			FString FileRelative = File;
			FPaths::MakePathRelativeTo(FileRelative, *(InRepositoryRoot / TEXT("")));

			if (Actions[Index] == TEXT("delete"))
			{
				if (!IFileManager::Get().Delete(*File, false /*RequireExists*/, true /*EvenReadOnly*/))
				{
					OutWarnings.Add(
						FText::Format(LOCTEXT("LoreMirrorDeleteFailed", "Failed to delete '{0}' while recreating the personal branch."), FText::FromString(FileRelative)
						).ToString()
					);
					++NumFailedDeletes;
					continue;
				}
			}
			else
			{
				IFileManager::Get().MakeDirectory(*FPaths::GetPath(File), true /*Tree*/);
				if (!LoreSourceControlAPI::RunFileWriteByPath(InRepositoryRoot, InRevision, File, File, OutMessages, OutWarnings, OutErrors))
				{
					OutWarnings.Add(
						FText::Format(LOCTEXT("LoreMirrorWriteFailed", "Failed to write '{0}' while recreating the personal branch."), FText::FromString(FileRelative)
						).ToString()
					);
					++NumFailedWrites;
					continue;
				}
			}
			OutAffectedFiles.Add(File);
		}

		if (NumFailedDeletes > 0 || NumFailedWrites > 0)
		{
			OutErrors.Add(
				FText::Format(LOCTEXT("LoreMirrorFailed", "The personal branch could not be recreated: {0} file delete(s) and {1} file write(s) failed."), FText::AsNumber(NumFailedDeletes), FText::AsNumber(NumFailedWrites)
				).ToString()
			);
			return false;
		}

		const TArray<FString> MetadataKeys = { ID_Metadata_MirroredRevision };
		const TArray<FString> MetadataValues = { InRevision };

		// Use '--force' to create a new revision even if no file changes needed to be applied.
		const FText Message = LoreSourceControlTexts::GetAutoSaveMirrorMessage(InRevision);
		if (!AutoCommit(InRepositoryRoot, Message.ToString(), TArray<FString>{ TEXT("--force") }, Files, TArray<FString>(), MetadataKeys, MetadataValues, OutMessages, OutWarnings, OutErrors, OutAffectedFiles))
		{
			return false;
		}
	}

	return true;
}

bool RevertAll(
	const FString& InRepositoryRoot,
	TArray<FString>& OutMessages,
	TArray<FString>& OutWarnings,
	TArray<FString>& OutErrors,
	TSet<FString>& OutAffectedFiles)
{
	const FString BranchId = LoreSourceControlCached::GetBranchId(InRepositoryRoot);
	const FString BranchSyncPoint = LoreSourceControlCached::GetBranchSyncPoint(InRepositoryRoot);
	const FString BranchParentId = LoreSourceControlCached::GetBranchParentId(InRepositoryRoot, BranchId);

	// Collect staged files to ensure their state is updated after the branch switch (eg: conflict files).
	if (!LoreSourceControlAPI::RunRepositoryStatusStaged(InRepositoryRoot, OutMessages, OutWarnings, OutErrors, OutAffectedFiles))
	{
		return false;
	}

	if (!LoreSourceControlAPI::RunBranchSwitchPreview(InRepositoryRoot, BranchParentId, BranchSyncPoint, TArray<FString>{ TEXT("--force"), TEXT("--reset") }, OutMessages, OutWarnings, OutErrors, OutAffectedFiles))
	{
		return false;
	}

	if (OutAffectedFiles.Num() > 0)
	{
		LoreSourceControlUtils::UnlinkPackagesOnMainThread(OutAffectedFiles.Array());
	}

	if (!LoreSourceControlAPI::RunBranchSwitch(InRepositoryRoot, BranchParentId, BranchSyncPoint, TArray<FString>{ TEXT("--force"), TEXT("--reset") }, OutMessages, OutWarnings, OutErrors, OutAffectedFiles))
	{
		return false;
	}

	if (!LoreSourceControlAPI::RunBranchArchive(InRepositoryRoot, BranchId, TArray<FString>(), OutMessages, OutWarnings, OutErrors))
	{
		// Not fatal.
	}

	return true;
}

}

#undef LOCTEXT_NAMESPACE
