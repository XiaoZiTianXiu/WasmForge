// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "LoreSourceControlBranchHistoryController.h"
#include "LoreSourceControlProvider.h"
#include "LoreSourceControlModule.h"
#include "LoreSourceControlPrivateOperations.h"
#include "LoreSourceControlSchema.h"
#include "LoreSourceControlChangelist.h"
#include "LoreSourceControlCVars.h"
#include "SourceControlProviders.h"
#include "LoreSourceControlAPI.h"
#include "LoreSourceControlUtils.h"
#include "ILoreSourceControlBranchExplorerController.h"
#include "LoreSourceControlCached.h"
#include "LoreSourceControlHandlers.h"
#include "LoreSourceControlPersonalBranch.h"
#include "ISourceControlModule.h"
#include "ISourceControlWindowsModule.h"
#include "SourceControlWindows.h"
#include "UnsavedAssetsTrackerModule.h"
#include "SourceControlHelpers.h"
#include "SourceControlOperations.h"
#include "AssetRegistry/IAssetRegistry.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "AssetDefinitionRegistry.h"
#include "AssetDefinition.h"
#include "AssetToolsModule.h"
#include "IAssetTools.h"
#include "DiffUtils.h"
#include "Framework/Application/SlateApplication.h"
#include "Framework/Notifications/NotificationManager.h"
#include "Widgets/Docking/SDockTab.h"
#include "Widgets/Notifications/SNotificationList.h"
#include "Logging/MessageLog.h"
#include "Async/ParallelFor.h"
#include "Misc/FileHelper.h"
#include "Misc/MessageDialog.h"
#include "Misc/PackageName.h"
#include "Misc/PackagePath.h"
#include "Misc/Paths.h"
#include "HAL/PlatformFileManager.h"
#include "HAL/FileManager.h"
#include "IContentBrowserSingleton.h"
#include "ContentBrowserModule.h"
#include "AssetViewUtils.h"
#include "EngineUtils.h"
#include "EngineAnalytics.h"
#include "LevelEditor.h"
#include "LevelEditorActions.h"
#include "Dialogs/Dialogs.h"
#include "Dialog/SMessageDialog.h"
#include "SLoreRestoreAsLatest.h"
#include "EditorModeManager.h"
#include "FileHelpers.h"
#include "Settings/EditorLoadingSavingSettings.h"
#include "UObject/Package.h"
#include "UObject/UObjectGlobals.h"

#define LOCTEXT_NAMESPACE "LoreSourceControlBranchHistoryController"

namespace Helpers
{

/** Returns whether the given version is compatible with this editor version */
static bool IsCompatible(const FString& InCompatibilityVersion)
{
	if (InCompatibilityVersion.IsEmpty())
	{
		return true;
	}

	const bool bIsCompatibilityCheckEnabled = LoreSourceControlCVars::CVarLoreRevisionControlCompatibilityCheckV2.GetValueOnAnyThread();
	if (!bIsCompatibilityCheckEnabled)
	{
		return true;
	}

	if (!FLoreSourceControlModule::Get().OnVersionCompatible().IsBound())
	{
		return true;
	}

	return FLoreSourceControlModule::Get().OnVersionCompatible().Execute(InCompatibilityVersion);
}

/** Returns whether the given branch is remotely archived */
static bool IsBranchRemotelyArchived(const FString& InRepositoryRoot, const FString& InBranchId)
{
	if (InRepositoryRoot.IsEmpty() || InBranchId.IsEmpty())
	{
		return false;
	}

	TSharedRef<FBranchInfo> Operation = ISourceControlOperation::Create<FBranchInfo>();
	Operation->SetBranch(InBranchId);

	if (FLoreSourceControlModule::Get().GetProvider().Execute(Operation, TArray<FString>{ InRepositoryRoot }) != ECommandResult::Succeeded)
	{
		// BranchInfo failure should not block check-in.
		return false;
	}

	return Operation->GetBranchInfo().FindRef(ELoreBranchInfoKeys::DeletedRemote).ToBool();
}

static bool IsPersonalBranch(const FString& InRepositoryRoot, const FString& InBranch)
{
	const FString RepositoryRoot = LoreSourceControlUtils::FindRepositoryRoot(InRepositoryRoot);
	if (RepositoryRoot.Len() > 0)
	{
		if (LoreSourceControlUtils::IsRepositoryV2(RepositoryRoot, /*bUseCache=*/true))
		{
			return LoreSourceControlCached::GetBranchCategory(RepositoryRoot, InBranch) == ID_BranchCategory_Personal;
		}
	}
	return false;
}

static FString GetLocalBranchId(const FString& InRepositoryRoot)
{
	const FString RepositoryRoot = LoreSourceControlUtils::FindRepositoryRoot(InRepositoryRoot);
	if (RepositoryRoot.Len() > 0)
	{
		if (LoreSourceControlUtils::IsRepositoryV2(RepositoryRoot, /*bUseCache=*/true))
		{
			return LoreSourceControlCached::GetLocalBranchId(RepositoryRoot);
		}
	}
	return FString();
}

static FString GetLocalBranchName(const FString& InRepositoryRoot)
{
	const FString RepositoryRoot = LoreSourceControlUtils::FindRepositoryRoot(InRepositoryRoot);
	if (RepositoryRoot.Len() > 0)
	{
		if (LoreSourceControlUtils::IsRepositoryV2(RepositoryRoot, /*bUseCache=*/true))
		{
			return LoreSourceControlCached::GetLocalBranchName(RepositoryRoot);
		}
	}
	return FString();
}

static FString GetLocalBranchPoint(const FString& InRepositoryRoot)
{
	const FString RepositoryRoot = LoreSourceControlUtils::FindRepositoryRoot(InRepositoryRoot);
	if (RepositoryRoot.Len() > 0)
	{
		if (LoreSourceControlUtils::IsRepositoryV2(RepositoryRoot, /*bUseCache=*/true))
		{
			return LoreSourceControlCached::GetBranchPoint(RepositoryRoot, GetLocalBranchId(InRepositoryRoot));
		}
	}
	return FString();
}

static FString GetLocalSnapshotId(const FString& InRepositoryRoot)
{
	const FString RepositoryRoot = LoreSourceControlUtils::FindRepositoryRoot(InRepositoryRoot);
	if (RepositoryRoot.Len() > 0)
	{
		if (LoreSourceControlUtils::IsRepositoryV2(RepositoryRoot, /*bUseCache=*/true))
		{
			return LoreSourceControlCached::GetLocalRevisionId(RepositoryRoot);
		}
	}
	return FString();
}

static FString GetBranchId(const FString& InRepositoryRoot, const FString& InBranch)
{
	const FString RepositoryRoot = LoreSourceControlUtils::FindRepositoryRoot(InRepositoryRoot);
	if (RepositoryRoot.Len() > 0)
	{
		if (LoreSourceControlUtils::IsRepositoryV2(RepositoryRoot, /*bUseCache=*/true))
		{
			return LoreSourceControlCached::GetBranchId(RepositoryRoot, InBranch);
		}
	}
	return FString();
}

static FString GetBranchName(const FString& InRepositoryRoot, const FString& InBranch)
{
	const FString RepositoryRoot = LoreSourceControlUtils::FindRepositoryRoot(InRepositoryRoot);
	if (RepositoryRoot.Len() > 0)
	{
		if (LoreSourceControlUtils::IsRepositoryV2(RepositoryRoot, /*bUseCache=*/true))
		{
			return LoreSourceControlCached::GetBranchName(RepositoryRoot, InBranch);
		}
	}
	return FString();
}

static FString GetParentBranchId(const FString& InRepositoryRoot, const FString& InBranch)
{
	const FString RepositoryRoot = LoreSourceControlUtils::FindRepositoryRoot(InRepositoryRoot);
	if (RepositoryRoot.Len() > 0)
	{
		if (LoreSourceControlUtils::IsRepositoryV2(RepositoryRoot, /*bUseCache=*/true))
		{
			return LoreSourceControlCached::GetBranchParentId(RepositoryRoot, InBranch);
		}
	}
	return FString();
}

static FString GetBranchPoint(const FString& InRepositoryRoot, const FString& InBranch)
{
	const FString RepositoryRoot = LoreSourceControlUtils::FindRepositoryRoot(InRepositoryRoot);
	if (RepositoryRoot.Len() > 0)
	{
		if (LoreSourceControlUtils::IsRepositoryV2(RepositoryRoot, /*bUseCache=*/true))
		{
			return LoreSourceControlCached::GetBranchPoint(RepositoryRoot, InBranch);
		}
	}
	return FString();
}

static FLoreSourceControlBranchPtr FindCachedBranch(const FString& InRepositoryRoot, const FString& InBranch)
{
	for (const FLoreSourceControlBranchRef& Branch : LoreSourceControlCached::GetBranches(InRepositoryRoot))
	{
		if (Branch->Id == InBranch)
		{
			return Branch;
		}
	}
	ensureMsgf(false, TEXT("Branch '%s' is not in the branch cache"), *InBranch);
	return nullptr;
}

static FString GetLatestSnapshotId(const FString& InRepositoryRoot)
{
	return FLoreSourceControlModule::Get().GetClientInfo().GetLatestSnapshotId(InRepositoryRoot);
}

static FString GetBranchRemoteHead(const FString& InRepositoryRoot, const FString& InBranch)
{
	const FString RepositoryRoot = LoreSourceControlUtils::FindRepositoryRoot(InRepositoryRoot);
	if (RepositoryRoot.Len() > 0)
	{
		if (LoreSourceControlUtils::IsRepositoryV2(RepositoryRoot, /*bUseCache=*/true))
		{
			return LoreSourceControlCached::GetBranchHeadIdRemote(RepositoryRoot, InBranch);
		}
	}
	return FString();
}

static uint64 GetLocalSnapshotSequence(const FString& InRepositoryRoot)
{
	const FString RepositoryRoot = LoreSourceControlUtils::FindRepositoryRoot(InRepositoryRoot);
	if (RepositoryRoot.Len() > 0)
	{
		if (LoreSourceControlUtils::IsRepositoryV2(RepositoryRoot, /*bUseCache=*/true))
		{
			return LoreSourceControlCached::GetRevisionNumber(GetLocalSnapshotId(InRepositoryRoot));
		}
	}
	return 0;
}

static uint64 GetLatestSnapshotSequence(const FString& InRepositoryRoot)
{
	return FLoreSourceControlModule::Get().GetClientInfo().GetLatestSnapshotSequence(InRepositoryRoot);
}

static int32 GetNumConflictsRemaining()
{
	return FLoreSourceControlModule::Get().GetProvider().GetNumConflictsRemaining();
}

/** Returns if there are uncommitted changes. */
static bool HasChangesToCheckIn()
{
	ISourceControlModule& SourceControlModule = ISourceControlModule::Get();
	if (SourceControlModule.IsEnabled() &&
		SourceControlModule.GetProvider().IsAvailable() &&
		SourceControlModule.GetProvider().HasChangesToCheckIn().IsSet())
	{
		return SourceControlModule.GetProvider().HasChangesToCheckIn().GetValue();
	}

	return 0;
}

/** Returns if there are uncommitted changes in the given repository. */
static bool HasChangesToCheckIn(const FString& InRepositoryRoot)
{
	return LoreSourceControlCached::GetLocalFileChanges(InRepositoryRoot) > 0;
}

/** Returns if there are branches to unarchive. */
static bool HasBranchesToUnarchive(TArray<TPair<FString, FString>>& OutBranchesToUnarchive)
{
	TArray<FString> ProjectDirectories;

	const TArray<FSourceControlProjectInfo>& Projects = LoreSourceControlUtils::GetSourceControlProjects();
	if (Projects.Num() > 0)
	{
		for (const FSourceControlProjectInfo& Project : Projects)
		{
			if (Project.ProjectDirectory.Len() > 0)
			{
				ProjectDirectories.Add(Project.ProjectDirectory);
			}
		}
	}
	else
	{
		const FString ProjectDirectory = LoreSourceControlUtils::GetSourceControlProjectDir();
		if (ProjectDirectory.Len() > 0)
		{
			ProjectDirectories.Add(ProjectDirectory);
		}
	}

	for (const FString& ProjectDirectory : ProjectDirectories)
	{
		const FString RepositoryRoot = LoreSourceControlUtils::FindRepositoryRoot(ProjectDirectory);
		const FString LocalBranchId = Helpers::GetLocalBranchId(RepositoryRoot);

		if (IsBranchRemotelyArchived(RepositoryRoot, LocalBranchId))
		{
			OutBranchesToUnarchive.AddUnique(TPair<FString, FString>(RepositoryRoot, LocalBranchId));
		}
	}

	return (OutBranchesToUnarchive.Num() > 0);
}

static bool HasCompatibleRevision()
{
	TArray<FString> ProjectDirectories;

	const TArray<FSourceControlProjectInfo>& Projects = LoreSourceControlUtils::GetSourceControlProjects();
	if (Projects.Num() > 0)
	{
		for (const FSourceControlProjectInfo& Project : Projects)
		{
			if (Project.ProjectDirectory.Len() > 0)
			{
				ProjectDirectories.Add(Project.ProjectDirectory);
			}
		}
	}
	else
	{
		const FString ProjectDirectory = LoreSourceControlUtils::GetSourceControlProjectDir();
		if (ProjectDirectory.Len() > 0)
		{
			ProjectDirectories.Add(ProjectDirectory);
		}
	}

	// If any project has a compatible revision we want to sync to go through.

	for (const FString& ProjectDirectory : ProjectDirectories)
	{
		const FString RepositoryRoot = LoreSourceControlUtils::FindRepositoryRoot(ProjectDirectory);
		const FString LocalBranchId = Helpers::GetLocalBranchId(RepositoryRoot);
		const FString RemoteBranchHead = Helpers::GetBranchRemoteHead(RepositoryRoot, LocalBranchId);
		const FString RevisionCompatiblityVersion = LoreSourceControlCached::GetRevisionCompatibilityVersion(RepositoryRoot, RemoteBranchHead);

		if (Helpers::IsCompatible(RevisionCompatiblityVersion))
		{
			return true;
		}
	}

	return ProjectDirectories.IsEmpty();
}

static void BuildBranchHistoryData(
	const TArray<FSourceControlChangelistRef>& InChangelists,
	const FString& InBranchId,
	const FString& InBranchPoint,
	int32 InNumSkippedChangelists,
	TArray<TSharedPtr<FLoreSourceControlBranchHistoryData>>& OutSnapshots)
{
	for (const FSourceControlChangelistRef& Item : MakeArrayView(InChangelists).RightChop(InNumSkippedChangelists))
	{
		FLoreSourceControlChangelistRef Changelist = StaticCastSharedRef<FLoreSourceControlChangelist>(Item);
		const LoreSchema::FSnapshot& Snapshot = Changelist->GetSnapshot();

		if (Snapshot.BranchId != InBranchId && Snapshot.Id != InBranchPoint)
		{
			continue;
		}

		FString CreatedByName;
		FString CreatedById;
		if (Snapshot.MergedBy.Len() > 0)
		{
			CreatedByName = Snapshot.MergedBy;
			CreatedById = Snapshot.MergedById;
		}
		else if (Snapshot.CommittedBy.Len() > 0)
		{
			CreatedByName = Snapshot.CommittedBy;
			CreatedById = Snapshot.CommittedById;
		}
		else if (Snapshot.CreatedBy.Len() > 0)
		{
			CreatedByName = Snapshot.CreatedBy;
			CreatedById = Snapshot.CreatedById;
		}
		else
		{
			CreatedByName = NSLOCTEXT("LoreSourceControl", "DefaultUser", "[Unknown user]").ToString();
			CreatedById = FString();
		}

		TSharedPtr<FLoreSourceControlBranchHistoryData> Data = MakeShared<FLoreSourceControlBranchHistoryData>();
		Data->Id = Snapshot.Id;
		Data->BranchId = Snapshot.BranchId;
		Data->ParentId = Snapshot.ParentIdSelf;
		Data->bIsSkipped = Snapshot.bIsSkipped;
		Data->bIsCompatible = Helpers::IsCompatible(Snapshot.CompatibilityVersion);
		Data->CreatedAt = Snapshot.CreatedAt;
		Data->CreatedBy.DisplayName = CreatedByName;
		Data->CreatedBy.Id = CreatedById;
		Data->Message = Snapshot.Message;
		Data->CompatibilityVersion = Snapshot.CompatibilityVersion;
		Data->PromotedFromSequence = Snapshot.PromotedFromSequence;
		Data->Sequence = Snapshot.Sequence;
		Data->Size = Snapshot.Size;

		OutSnapshots.Add(Data);
	}
}

}

namespace DiffHelpers
{

/** Revisions past this size are not diffed */
static constexpr uint64 MaxDiffDownloadSize = 20 * 1024 * 1024;

/** Labels one side of a diff, falling back to the workspace copy's label when the revision is not among the loaded snapshots */
static FRevisionInfo MakeRevisionInfo(const TArray<TSharedPtr<FLoreSourceControlBranchHistoryData>>& InSnapshots, const FString& InRevisionId)
{
	const TSharedPtr<FLoreSourceControlBranchHistoryData>* Snapshot = InRevisionId.IsEmpty() ? nullptr : InSnapshots.FindByPredicate(
		[&InRevisionId](const TSharedPtr<FLoreSourceControlBranchHistoryData>& Item) { return Item->Id == InRevisionId; });
	if (Snapshot == nullptr)
	{
		return FRevisionInfo::InvalidRevision();
	}

	// Lore holds no changelist apart from the revision, so the sequence number labels both, as in the history window.
	FRevisionInfo Info;
	Info.Revision = FString::Printf(TEXT("%llu"), (*Snapshot)->Sequence);
	Info.Changelist = StaticCast<int32>((*Snapshot)->Sequence);
	Info.Date = (*Snapshot)->CreatedAt;
	return Info;
}

/** Returns the revision the given revision follows, empty at the start of history or when it is not among the loaded snapshots */
static FString GetRevisionParentId(const TArray<TSharedPtr<FLoreSourceControlBranchHistoryData>>& InSnapshots, const FString& InRevisionId)
{
	const TSharedPtr<FLoreSourceControlBranchHistoryData>* Snapshot = InSnapshots.FindByPredicate(
		[&InRevisionId](const TSharedPtr<FLoreSourceControlBranchHistoryData>& Item) { return Item->Id == InRevisionId; });

	return Snapshot != nullptr ? (*Snapshot)->ParentId : FString();
}

/** Writes the given revision of a file to a scratch location, returning empty when there is no such revision or the write failed */
static FString GetRevisionFile(const FString& InFile, const FString& InRevisionId)
{
	if (InRevisionId.IsEmpty())
	{
		return FString();
	}

	// Lore identifies a changelist by its revision id, which is the revision to write the file at.
	TSharedRef<FGetFile> Operation = ISourceControlOperation::Create<FGetFile>(InRevisionId, FString(), InFile, /*bInIsShelve=*/false);
	if (ISourceControlModule::Get().GetProvider().Execute(Operation, TArray<FString>{ InFile }) != ECommandResult::Succeeded)
	{
		return FString();
	}

	return Operation->GetOutPackageFilename();
}

/** Fetches the given revisions of a file and opens the editor's diff. An empty revision id stands in for a version that does not exist, and a new file given outright replaces fetching one. */
static void DiffRevisions(
	const TArray<TSharedPtr<FLoreSourceControlBranchHistoryData>>& InSnapshots,
	const FString& InFile,
	const FString& InOldRevisionId,
	const FString& InNewFile,
	const FString& InNewRevisionId)
{
	const FString OldFile = GetRevisionFile(InFile, InOldRevisionId);
	const FString NewFile = InNewFile.IsEmpty() ? GetRevisionFile(InFile, InNewRevisionId) : InNewFile;
	if ((OldFile.IsEmpty() && !InOldRevisionId.IsEmpty()) || (NewFile.IsEmpty() && !InNewRevisionId.IsEmpty()))
	{
		return;
	}

	IAssetTools& AssetTools = FModuleManager::LoadModuleChecked<FAssetToolsModule>("AssetTools").Get();

	if (FPackageName::IsPackageFilename(InFile))
	{
		const FPackagePath PackagePath = FPackagePath::FromLocalPath(InFile);
		const FString AssetName = FPaths::GetBaseFilename(InFile);

		UPackage* OldPackage = OldFile.IsEmpty() ? nullptr : DiffUtils::LoadPackageForDiff(FPackagePath::FromLocalPath(OldFile), PackagePath);
		UPackage* NewPackage = NewFile.IsEmpty() ? nullptr : DiffUtils::LoadPackageForDiff(FPackagePath::FromLocalPath(NewFile), PackagePath);

		UObject* OldAsset = OldPackage != nullptr ? FindObject<UObject>(OldPackage, *AssetName) : nullptr;
		if (OldPackage != nullptr && OldAsset == nullptr)
		{
			OldAsset = OldPackage->FindAssetInPackage();
		}

		UObject* NewAsset = NewPackage != nullptr ? FindObject<UObject>(NewPackage, *AssetName) : nullptr;
		if (NewPackage != nullptr && NewAsset == nullptr)
		{
			NewAsset = NewPackage->FindAssetInPackage();
		}

		if (OldAsset != nullptr || NewAsset != nullptr)
		{
			// A version that does not exist is handed over as null, which the asset diff shows as an addition or a deletion.
			AssetTools.DiffAssets(
				OldAsset,
				NewAsset,
				MakeRevisionInfo(InSnapshots, InOldRevisionId),
				MakeRevisionInfo(InSnapshots, InNewRevisionId)
			);
		}
	}
	else
	{
		// A version that does not exist stands in as an empty file, so the tool shows it as wholly added or removed.
		auto MakeTextFile = [&InFile](const FString& InTextFile) -> FString
			{
				if (!InTextFile.IsEmpty() && FPaths::FileExists(InTextFile))
				{
					return InTextFile;
				}

				const FString BaseFile = FPaths::GetBaseFilename(InFile);
				const FString Extension = FPaths::GetExtension(InFile, /*bIncludeDot=*/true);
				const FString EmptyFile = FPaths::CreateTempFilename(*FPaths::DiffDir(), *(BaseFile + TEXT("-Empty-")), *Extension);
				return FFileHelper::SaveStringToFile(FString(), *EmptyFile) ? EmptyFile : FString();
			};

		AssetTools.CreateDiffProcess(
			GetDefault<UEditorLoadingSavingSettings>()->TextDiffToolPath.FilePath,
			MakeTextFile(OldFile),
			MakeTextFile(NewFile)
		);
	}
}

}

class FLoreSourceControlBranchHistoryController : public ILoreSourceControlBranchHistoryController
{
public:

	/** Custom return type used by the Check In Warning Dialog */
	enum ECheckInDialogResult
	{
		CheckIn = 0,
		Revert = 1,
		Cancel = 2,
	};

	FLoreSourceControlBranchHistoryController()
	{
		EndDate = FDateTime::Today();
		StartDate = FDateTime::MinValue();
	
		// Configure the date filters.
		DateFilters.Emplace(LOCTEXT("DateFilter_NoFilter", "No date filter"));
		DateFilters.Emplace(LOCTEXT("DateFilter_PastDay", "Last day"));
		DateFilters.Emplace(LOCTEXT("DateFilter_PastTwoDays", "Last 2 days"));
		DateFilters.Emplace(LOCTEXT("DateFilter_PastThreeDays", "Last 3 days"));
		DateFilters.Emplace(LOCTEXT("DateFilter_PastWeek", "Last week"));
		DateFilters.Emplace(LOCTEXT("DateFilter_PastTwoWeeks", "Last 2 weeks"));
		DateFilters.Emplace(LOCTEXT("DateFilter_PastMonth", "Last month"));
		DateFilters.Emplace(LOCTEXT("DateFilter_PastThreeMonth", "Last 3 months"));
		DateFilters.Emplace(LOCTEXT("DateFilter_PastSixMonth", "Last 6 months"));
		DateFilters.Emplace(LOCTEXT("DateFilter_PastYear", "Last year"));
		DateFilter = 0;

		// AddSP doesn't work within a constructor function.
		TickHandle = FTSTicker::GetCoreTicker().AddTicker(
			FTickerDelegate::CreateLambda(
				[this](float)
				{
					Tick();
					return true;
				}), 0.1f
		);
	}

	virtual ~FLoreSourceControlBranchHistoryController() override
	{
		if (FLoreSourceControlModule* Module = FLoreSourceControlModule::TryGet())
		{
			Module->GetProvider().UnregisterSourceControlStateChanged_Handle(StateChangedDelegateHandle);
			Module->OnNewSnapshot().Remove(NewSnapshotDelegateHandle);
		}

		NewSnapshotDelegateHandle.Reset();
		StateChangedDelegateHandle.Reset();

		FTSTicker::RemoveTicker(TickHandle);
		TickHandle.Reset();
	}

	void Tick()
	{
		if (!bInitialized)
		{
			// When a new snapshot is available, refresh the snapshot list.
			NewSnapshotDelegateHandle = FLoreSourceControlModule::Get().OnNewSnapshot().AddSPLambda(this,
				[this](bool bYours)
				{
					Refresh();
					Snapshots.Empty();
				});

			// When a state changes, potentially refresh the snapshot list.
			StateChangedDelegateHandle = FLoreSourceControlModule::Get().GetProvider().RegisterSourceControlStateChanged_Handle(
				FSourceControlStateChanged::FDelegate::CreateSPLambda(this,
				[this]()
				{
					const FString LocalBranchId = Helpers::GetLocalBranchId(InspectingProjectRepositoryRoot);
					const FString LocalBranchName = Helpers::GetLocalBranchName(InspectingProjectRepositoryRoot);
					const FString LocalBranchPoint = Helpers::GetLocalBranchPoint(InspectingProjectRepositoryRoot);
					const FString LocalSnapshotId = Helpers::GetLocalSnapshotId(InspectingProjectRepositoryRoot);
					const uint64  LocalSnapshotSequence = Helpers::GetLocalSnapshotSequence(InspectingProjectRepositoryRoot);
					const int32   LocalNumConflicts = Helpers::GetNumConflictsRemaining();
					const FString LatestSnapshotId = Helpers::GetLatestSnapshotId(InspectingProjectRepositoryRoot);
					const uint64  LatestSnapshotSequence = Helpers::GetLatestSnapshotSequence(InspectingProjectRepositoryRoot);
					const bool bChanged =
						LocalBranchId != ProjectBranchId ||
						LocalBranchPoint != ProjectBranchPoint ||
						LocalSnapshotId != ProjectSnapshotId ||
						LatestSnapshotId != ProjectLatestSnapshotId ||
						LocalNumConflicts != ProjectNumConflicts;

					if (bChanged && !bPollInProgress)
					{
						Refresh();
						Snapshots.Empty();
					}
				})
			);

			bInitialized = true;
		}

		// When connected to a new project, refresh the snapshot list.
		const TArray<FString> SourceControlProjectPaths = LoreSourceControlUtils::GetSourceControlProjectDirs();
		const TArray<FString> SourceControlRepositoryPaths = LoreSourceControlUtils::GetSourceControlRepositories();
		if (RepositoryPaths != SourceControlRepositoryPaths || ProjectPaths != SourceControlProjectPaths)
		{
			// Set new project directory.
			RepositoryPaths = SourceControlRepositoryPaths;
			ProjectPaths = SourceControlProjectPaths;
			ProjectRepositoryRoot = LoreSourceControlUtils::FindRepositoryRoot(LoreSourceControlUtils::GetSourceControlProjectDir());
			ProjectBranchId = Helpers::GetLocalBranchId(ProjectRepositoryRoot);
			ProjectBranchName = Helpers::GetLocalBranchName(ProjectRepositoryRoot);
			ProjectBranchPoint = Helpers::GetLocalBranchPoint(ProjectRepositoryRoot);
			ProjectSnapshotId = Helpers::GetLocalSnapshotId(ProjectRepositoryRoot);
			ProjectSnapshotSequence = Helpers::GetLocalSnapshotSequence(ProjectRepositoryRoot);
			ProjectLatestSnapshotId = Helpers::GetLatestSnapshotId(ProjectRepositoryRoot);
			ProjectLatestSnapshotSequence = Helpers::GetLatestSnapshotSequence(ProjectRepositoryRoot);
			ProjectNumConflicts = Helpers::GetNumConflictsRemaining();
			InspectingProjectRepositoryRoot = ProjectRepositoryRoot;
			InspectingBranchId = ProjectBranchId;
			InspectingBranchName = ProjectBranchName;
			InspectingBranchPoint = ProjectBranchPoint;

			// Request SourceControl poll if there's an active project.
			bPollRequested = !ProjectRepositoryRoot.IsEmpty();

			// Reset caches.
			Snapshots.Empty();
			bLastRevisionLoaded = false;
			AssetsForSnapshot.Empty();
			BytesForSnapshot.Empty();

			// Reset date range.
			EndDate = FDateTime::Today();
			StartDate = FDateTime::MinValue();
			DateFilter = 0;

			// Broadcast.
			OnSourceControlBranchHistoryChanged.Broadcast(Snapshots);
		}

		// When a day changes at midnight, re-apply the day filter.
		const FDateTime Today = FDateTime::Today();
		if (EndDate.GetDate() != Today.GetDate())
		{
			// Re-apply the filter to update EndDate / StartDate.
			RequestDateFilterChange(GetSelectedDateFilter());
		}

		// When a poll is requested, do it when source control becomes available.
		if (bPollRequested && !bPollInProgress)
		{
			DoRefresh();
		}
	}

	virtual FReply SyncLatest() override
	{
		if (!Helpers::HasCompatibleRevision())
		{
			ShowNotCompatibleDialog(0, FString());
			return FReply::Handled();
		}

		if (IsRewound() && LoreSourceControlHandlers::CanBackupLocalChanges())
		{
			LoreSourceControlHandlers::BackupLocalChanges(/*bInInteractive*/false);
		}

		if (IsRewound() && Helpers::HasChangesToCheckIn())
		{
			ECheckInDialogResult Result = ShowSyncLatestWhileRewoundDialog();
			if (Result == ECheckInDialogResult::CheckIn)			// User has chosen to bring changes to latest before syncing
			{
				// Do nothing, continue to sync
			}
			else if (Result == ECheckInDialogResult::Revert)		// User has chosen to revert local changes before syncing to latest
			{
				if (!RevertAllChanges())
				{
					return FReply::Handled();
				}
			}
			else													// User has cancelled
			{
				// Do nothing and return immediately
				return FReply::Handled();
			}
		}

		// Re-focus after world reload.
		const bool bBranchHistoryActive = FLoreSourceControlModule::Get().IsBranchHistoryActive();
		if (FSourceControlWindows::SyncLatest())
		{
			const bool bConflictResolutionActive = FLoreSourceControlModule::Get().IsConflictResolutionActive();
			if (bBranchHistoryActive && !bConflictResolutionActive)
			{
				FLoreSourceControlModule::Get().RequestBranchHistoryPanelFocus();
			}
		}

		return FReply::Handled();
	}

	virtual FReply CheckInChanges() override
	{
		// Avoid showing the dialog if there is already one open
		if (bMenuInProgress)
		{
			return FReply::Handled();
		}

		TArray<TPair<FString, FString>> BranchesToUnarchive;
		if (Helpers::HasBranchesToUnarchive(BranchesToUnarchive))
		{
			if (!ShowUnarchiveOnCheckInDialog(BranchesToUnarchive))
			{
				return FReply::Handled(); // User cancelled
			}

			for (const TPair<FString, FString>& Entry : BranchesToUnarchive)
			{
				if (!LoreSourceControlHandlers::UnarchiveBranch(Entry.Key, Entry.Value))
				{
					return FReply::Handled(); // Unarchive failed; UnarchiveBranch already surfaced a notification.
				}
			}
		}

		bMenuInProgress = FSourceControlWindows::ChoosePackagesToCheckIn(FSourceControlWindowsOnCheckInComplete::CreateSPLambda(this,
			[this](const FCheckinResultInfo& Info) {
				bMenuInProgress = false;
			}
		));

		return FReply::Handled();
	}

	virtual FReply SyncTo(const FString& InRevision) override
	{
		// Grab the snapshot we're syncing to
		TSharedPtr<FLoreSourceControlBranchHistoryData>* SnapshotPtr = Snapshots.FindByPredicate([InRevision](TSharedPtr<FLoreSourceControlBranchHistoryData> Item) { return Item->Id == InRevision; });
		if (!SnapshotPtr)
		{
			return FReply::Handled();
		}

		// Check if it's compatible.
		TSharedPtr<FLoreSourceControlBranchHistoryData> Snapshot = *SnapshotPtr;
		if (!Snapshot->bIsCompatible)
		{
			ShowNotCompatibleDialog(Snapshot->Sequence, Snapshot->CompatibilityVersion);
			return FReply::Handled();
		}

		// Check if it's created on the current branch. The branch point is an exception: it belongs to the parent
		// branch, but rewinding to it keeps the client on the current branch, so it is a valid sync target.
		if (Snapshot->BranchId != ProjectBranchId && Snapshot->Id != ProjectBranchPoint)
		{
			ShowNotOnBranchDialog(Snapshot->Sequence, Snapshot->BranchId);
			return FReply::Handled();
		}

		if (InRevision == GetLatestSnapshotId())								// Sync to Latest revision requested
		{
			if (IsRewound() && LoreSourceControlHandlers::CanBackupLocalChanges())
			{
				LoreSourceControlHandlers::BackupLocalChanges(/*bInInteractive*/false);
			}

			if (IsRewound() && Helpers::HasChangesToCheckIn(InspectingProjectRepositoryRoot))
			{
				ECheckInDialogResult Result = ShowSyncLatestWhileRewoundDialog();
				if (Result == ECheckInDialogResult::CheckIn)			// User has chosen to bring changes to latest before syncing
				{
					// Do nothing, continue to sync
				}
				else if (Result == ECheckInDialogResult::Revert)		// User has chosen to revert local changes before syncing to latest
				{
					if (!RevertAllChanges())
					{
						return FReply::Handled();
					}
				}
				else													// User has cancelled
				{
					// Do nothing and return immediately
					return FReply::Handled();
				}
			}

			return SyncRevision(InRevision);
		}
		else																	// Rewind to previous revision requested
		{
			if (!Helpers::HasChangesToCheckIn(InspectingProjectRepositoryRoot) &&
				FUnsavedAssetsTrackerModule::Get().GetUnsavedAssetNum() == 0 &&
				!LoreSourceControlPersonalBranch::IsActive(InspectingProjectRepositoryRoot))	// There are no local changes to check in or unsaved changes, execute rewind
			{
				return SyncRevision(InRevision);
			}
			else											// Local changes exist that need to be checked in or reverted
			{
				FUnsavedAssetsTrackerModule::Get().PromptToSavePackages();		// Request to save unsaved changes before checking in / reverting
				if (IsRewound())							// The client is already rewound to a previous version
				{
					if (ShowFurtherRewindDialog(Snapshot->Sequence))	// Warn the user of further rewind
					{
						if (!RevertAllChanges())
						{
							return FReply::Handled();
						}

						return SyncRevision(InRevision);
					}
					else
					{
						return FReply::Handled();
					}
				}
				else										// The client is not rewound
				{
					ECheckInDialogResult Result = ShowCheckInDialog();		// Ask user whether they want to check in or discard their changes
					if (Result == ECheckInDialogResult::CheckIn)			// User has chosen to check in changes
					{
						// Note that after checking in changes, the user 
						// will have to click on the rewind button again
						return CheckInChanges();
					}
					else if (Result == ECheckInDialogResult::Revert)		// User has chosen to revert local changes before rewinding
					{
						if (!RevertAllChanges())
						{
							return FReply::Handled();
						}

						return SyncRevision(InRevision);
					}
					else													// User has cancelled
					{
						return FReply::Handled();
					}
				}
			}
		}
	}

	virtual FReply RestoreAsLatest(const FString& InRepositoryRoot) override
	{
		TArray<TPair<FString, FString>> BranchesToUnarchive;
		if (Helpers::HasBranchesToUnarchive(BranchesToUnarchive))
		{
			TPair<FString, FString>* EntryPtr = Algo::FindByPredicate(BranchesToUnarchive,
				[&InRepositoryRoot](const TPair<FString, FString>& Entry)
				{
					return InRepositoryRoot == Entry.Key;
				}
			);

			if (EntryPtr != nullptr)
			{
				if (!ShowUnarchiveOnRestoreAsLatestDialog(InRepositoryRoot))
				{
					return FReply::Handled(); // User cancelled.
				}

				if (!LoreSourceControlHandlers::UnarchiveBranch(EntryPtr->Key, EntryPtr->Value))
				{
					return FReply::Handled(); // Unarchive failed; UnarchiveBranch already surfaced a notification.
				}
			}
		}

		TArray<TSharedPtr<FLoreSourceControlBranchHistoryData>> RevisionsToSkip;
		if (!FetchRevisionsToSkip(InRepositoryRoot, RevisionsToSkip))
		{
			// Promoting without showing which revisions get skipped would hide the consequence, so stop instead.
			LoreSourceControlHandlers::DisplaySourceControlOperationNotification(
				LOCTEXT("RevisionsToSkipError", "Could not complete Restore as Latest because the revision list could not be retrieved. See the log for further information."), SNotificationItem::CS_Fail
			);
			return FReply::Handled();
		}

		FString Description;
		if (!ShowRestoreAsLatestDialog(InRepositoryRoot, RevisionsToSkip, Description))
		{
			return FReply::Handled();
		}

		ISourceControlProvider& SourceControlProvider = FLoreSourceControlModule::Get().GetProvider();
		if (SourceControlProvider.IsAvailable())
		{
			TSharedRef<FRestore> PromoteOperation = ISourceControlOperation::Create<FRestore>();
			PromoteOperation->SetDescription(MoveTemp(Description));

			if (SourceControlProvider.Execute(PromoteOperation, TArray<FString>{ InRepositoryRoot }) != ECommandResult::Succeeded)
			{
				const bool bCanPromptUser = LoreSourceControlUtils::CanPromptUser();
				if (bCanPromptUser)
				{
					const bool bPromoteFailedConflict = PromoteOperation->GetResultInfo().Tags.Contains(TEXT("HttpStatusCode.Conflict"));
					const bool bPromoteFailedNotAtLatest = PromoteOperation->GetResultInfo().Tags.Contains(TEXT("HttpStatusCode.NotAtLatest"));

					if (bPromoteFailedConflict)
					{
						FSourceControlWindows::FCheckedOutSetupInfo SetupInfo;
						SetupInfo.TitleText = LOCTEXT("ErrorPromoting", "Restore as Latest failed");
						SetupInfo.MessageText = LOCTEXT("LockedByOtherUserError", "Could not complete Restore as Latest because some of the affected files are locked by other users.\r\nAsk your team members to release their locks and try again.");
						SetupInfo.CloseText = LOCTEXT("Ok", "Ok");

						FSourceControlWindows::PromptForCheckedOut(/*bUseSourceControlStateCache*/true, PromoteOperation->GetCheckedOut(), SetupInfo);
					}
					else if (bPromoteFailedNotAtLatest)
					{
						LoreSourceControlHandlers::DisplaySourceControlOperationNotification(
							LOCTEXT("SnapshotStaleError", "Could not complete Restore as Latest because the latest known revision provided is no longer the most recent.\r\nPlease try again."), SNotificationItem::CS_Fail
						);
					}
					else
					{
						LoreSourceControlHandlers::DisplaySourceControlOperationNotification(
							LOCTEXT("GenericError", "Could not complete Restore as Latest. See the log for further information."), SNotificationItem::CS_Fail
						);
					}
				}
			}
		}

		return FReply::Handled();
	}

	FReply SyncRevision(const FString& InRevision)
	{
		// Re-focus after world reload.
		const bool bBranchHistoryActive = FLoreSourceControlModule::Get().IsBranchHistoryActive();
		if (FSourceControlWindows::SyncRevision(InRevision))
		{
			const bool bConflictResolutionActive = FLoreSourceControlModule::Get().IsConflictResolutionActive();
			if (bBranchHistoryActive && !bConflictResolutionActive)
			{
				FLoreSourceControlModule::Get().RequestBranchHistoryPanelFocus();
			}
		}

		return FReply::Handled();
	}

	bool RevertAllChanges()
	{
		return LoreSourceControlHandlers::RevertAllChanges();
	}

private:

	bool ShowRestoreAsLatestDialog(const FString& InRepositoryRoot, const TArray<TSharedPtr<FLoreSourceControlBranchHistoryData>>& InRevisionsToSkip, FString& OutDescription)
	{
		if (LoreSourceControlUtils::CanPromptUser())
		{
			TSharedRef<SWindow> NewWindow = SNew(SWindow)
				.SizingRule(ESizingRule::Autosized)
				.SupportsMaximize(false)
				.SupportsMinimize(false);

			// The controller's cached sequence tracks the Branch History panel's project, not the restored repository.
			NewWindow->SetTitle(FText::Format(LOCTEXT("WindowTitle", "Restore revision {0} as Latest"), Helpers::GetLocalSnapshotSequence(InRepositoryRoot)));

			TSharedRef<SLoreRestoreAsLatestWidget> RestoreAsLatestWidget =
				SNew(SLoreRestoreAsLatestWidget)
				.ParentWindow(NewWindow)
				.Controller(LoreSourceControlBranchHistoryController::Get())
				.Items(InRevisionsToSkip)
				.RepositoryRoot(InRepositoryRoot);

			NewWindow->SetContent(
				RestoreAsLatestWidget
			);

			FSlateApplication::Get().AddModalWindow(NewWindow, NULL);

			OutDescription = RestoreAsLatestWidget->GetDescription().ToString();

			return RestoreAsLatestWidget->GetResult() == ERestoreAsLatestResults::RESTOREASLATEST_OK;
		}
		else
		{
			OutDescription = FText::Format(LOCTEXT("RestoreAsLatestDefaultDescription", "Restore revision {0} as Latest"), Helpers::GetLocalSnapshotSequence(InRepositoryRoot)).ToString();
			return true;
		}
	}


	bool ShowUnarchiveOnCheckInDialog(const TArray<TPair<FString, FString>>& InBranchesToUnarchive)
	{
		if (LoreSourceControlUtils::CanPromptUser())
		{
			enum { Unarchive_Continue = 0, Unarchive_Cancel = 1 };

			TStringBuilder<4096> Builder;
			Builder.Append(LOCTEXT("UnarchiveOnRestoreAsLatestMessage1", "The following branch(es) are currently archived on the server:\n").ToString());
			for (const TPair<FString, FString>& Entry : InBranchesToUnarchive)
			{
				const FString& LocalBranchId = Entry.Value;
				const FString& RepositoryRoot = Entry.Key;
				const FString ProjectName = FPaths::GetCleanFilename(Entry.Key);
				const FString BranchName = Helpers::GetBranchName(RepositoryRoot, LocalBranchId);
				Builder.Append(FString::Printf(TEXT("- '%s' on '%s'\n"), *BranchName, *ProjectName));
			}
			Builder.Append(TEXT("\n"));
			Builder.Append(LOCTEXT("UnarchiveOnRestoreAsLatestMessage2",
				"To check in your changes, the branch(es) must first be restored. "
				"If you continue, the branch(es) will be restored before checking in the changes.\n\n"
				"Do you want to restore the branch(es) and continue?").ToString());

			const FText UnarchiveOnCheckInTitle = LOCTEXT("UnarchiveOnCheckInTitle", "Target Branch is Archived");
			const FText UnarchiveOnCheckInMessage = FText::FromString(Builder.ToString());

			const TSharedRef<SMessageDialog> UnarchiveOnCheckInDialog = SNew(SMessageDialog)
				.Title(UnarchiveOnCheckInTitle)
				.Message(UnarchiveOnCheckInMessage)
				.Icon(FAppStyle::GetBrush("Icons.WarningWithColor.Large"))
				.Buttons({
					SMessageDialog::FButton(LOCTEXT("UnarchiveOnCheckInDialog_ContinueText", "Restore and Continue"))
					.SetPrimary(true),
					SMessageDialog::FButton(LOCTEXT("UnarchiveOnCheckInDialog_CancelText", "Cancel"))
					});

			return UnarchiveOnCheckInDialog->ShowModal(Unarchive_Cancel) == Unarchive_Continue;
		}

		return true;
	}

	bool ShowUnarchiveOnRestoreAsLatestDialog(const FString& InRepositoryRoot)
	{
		if (LoreSourceControlUtils::CanPromptUser())
		{
			enum { Unarchive_Continue = 0, Unarchive_Cancel = 1 };

			const FString LocalBranchName = Helpers::GetLocalBranchName(InRepositoryRoot);

			const FText UnarchiveOnRestoreAsLatestTitle = LOCTEXT("UnarchiveOnRestoreAsLatestTitle", "Target Branch is Archived");
			const FText UnarchiveOnRestoreAsLatestMessage = FText::Format(LOCTEXT("UnarchiveOnRestoreAsLatestMessage",
				"The branch '{0}' is currently archived on the server.\n\n"
				"To restore a revision as the latest, the branch must first be restored. "
				"If you continue, the branch will be restored before restoring the revision.\n\n"
				"Do you want to restore the branch and continue?"),
				FText::FromString(LocalBranchName));

			const TSharedRef<SMessageDialog> UnarchiveOnRestoreAsLatestDialog = SNew(SMessageDialog)
				.Title(UnarchiveOnRestoreAsLatestTitle)
				.Message(UnarchiveOnRestoreAsLatestMessage)
				.Icon(FAppStyle::GetBrush("Icons.WarningWithColor.Large"))
				.Buttons({
					SMessageDialog::FButton(LOCTEXT("UnarchiveOnRestoreAsLatestDialog_ContinueText", "Restore and Continue"))
					.SetPrimary(true),
					SMessageDialog::FButton(LOCTEXT("UnarchiveOnRestoreAsLatestDialog_CancelText", "Cancel"))
					});

			return UnarchiveOnRestoreAsLatestDialog->ShowModal(Unarchive_Cancel) == Unarchive_Continue;
		}
		
		return true;
	}

	ECheckInDialogResult ShowCheckInDialog()
	{
		if (LoreSourceControlUtils::CanPromptUser())
		{
			const FText CheckInTitle = LOCTEXT("CheckInDialogTitle", "Check In Before Rewinding");
			const FText CheckInMessage = LOCTEXT("CheckInDialogMessage",
				"You have local changes that are not yet checked in. "
				"Before you can rewind to an older revision, you must either check in or revert these local changes.");

			TSharedRef<SMessageDialog> CheckInWarningDialog = SNew(SMessageDialog)
				.Title(CheckInTitle)
				.Message(CheckInMessage)
				.Icon(FAppStyle::GetBrush("Icons.WarningWithColor.Large"))
				.Buttons({
					SMessageDialog::FButton(LOCTEXT("CheckInDialog_CheckinText", "Check in my changes"))
					.SetPrimary(true),
					SMessageDialog::FButton(LOCTEXT("CheckInDialog_RevertText", "Revert my changes and continue")),
					SMessageDialog::FButton(LOCTEXT("CheckInDialog_CancelText", "Cancel"))
					});

			return static_cast<ECheckInDialogResult>(CheckInWarningDialog->ShowModal(Cancel));
		}

		UE_LOGF(LogSourceControl, Warning, "Not rewinding: that would discard changes made.");
		return ECheckInDialogResult::Cancel;
	}

	ECheckInDialogResult ShowSyncLatestWhileRewoundDialog()
	{
		if (LoreSourceControlUtils::CanPromptUser())
		{
			const FText CheckInTitle = LOCTEXT("SyncLatestWhileRewoundTitle", "Changes Made While Rewound");
			const FText CheckInMessage = FText::Format(LOCTEXT("SyncLatestWhileRewoundMessage",
				"You have made changes while rewound to revision {0}. You can either bring your changes "
				"forward alongside the latest snapshot, or revert your changes and sync a clean copy of the latest revision."), GetLocalSnapshotSequence(InspectingProjectRepositoryRoot));

			TSharedRef<SMessageDialog> CheckInWarningDialog = SNew(SMessageDialog)
				.Title(CheckInTitle)
				.Message(CheckInMessage)
				.Icon(FAppStyle::GetBrush("Icons.WarningWithColor.Large"))
				.Buttons({
					SMessageDialog::FButton(LOCTEXT("SyncLatestWhileRewoundDialog_CheckinText", "Bring my changes and sync"))
					.SetPrimary(true),
					SMessageDialog::FButton(LOCTEXT("SyncLatestWhileRewound_RevertText", "Revert my changes and sync")),
					SMessageDialog::FButton(LOCTEXT("SyncLatestWhileRewound_CancelText", "Cancel"))
					});

			return static_cast<ECheckInDialogResult>(CheckInWarningDialog->ShowModal(Cancel));
		}
		
		UE_LOGF(LogSourceControl, Warning, "Not syncing latest while rewound: that would discard changes made while rewound.");
		return ECheckInDialogResult::Cancel;
	}

	bool ShowFurtherRewindDialog(uint64 RequestedSequence)
	{
		if (LoreSourceControlUtils::CanPromptUser())
		{
			const FText FurtherRewindTitle = LOCTEXT("FurtherRewindDialogTitle", "Changes Made While Rewound");
			const FText FurtherRewindMessage = FText::Format(LOCTEXT("FurtherRewindDialogMessage",
				"You have made changes while rewound to revision {0}.\r\n\r\n"
				"To rewind to a different revision immediately, you must first discard your changes.\r\n\r\n"
				"To keep your changes, cancel this operation. Then, either sync to the latest revision or restore revision {0} as the latest. Finally, check in your changes."), GetLocalSnapshotSequence(InspectingProjectRepositoryRoot));

			FSuppressableWarningDialog::FSetupInfo Info(FurtherRewindMessage, FurtherRewindTitle, TEXT("ShowFurtherRewindWarning"), GEditorPerProjectIni);
			Info.ConfirmText = FText::Format(LOCTEXT("FurtherRewindDialog_ConfirmText", "Discard my changes and rewind to {0}"), RequestedSequence);
			Info.CancelText = LOCTEXT("FurtherRewindDialog_CancelText", "Cancel");
			Info.CheckBoxText = LOCTEXT("FurtherRewindDialog_CheckBoxText", "Don't show this again");
			Info.bDefaultToSuppressInTheFuture = false;

			FSuppressableWarningDialog FurtherRewindWarningDialog(Info);
			return FurtherRewindWarningDialog.ShowModal() != FSuppressableWarningDialog::EResult::Cancel;
		}

		UE_LOGF(LogSourceControl, Warning, "Not rewinding to revision %llu: that would discard changes made while rewound.", RequestedSequence);
		return false;
	}

	void ShowNotCompatibleDialog(uint64 SnapshotSequence, const FString& SnapshotCompatibilityVersion)
	{
		const FString EditorVersion = FLoreSourceControlModule::Get().GetCompatibilityVersion();
		const FString RevisionVersion = SnapshotCompatibilityVersion;

		const FText NotCompatibleTitle = LOCTEXT("SyncNotCompatibleTitle", "Editor version not compatible");
		const FText NotCompatibleMessage = FText::Format(LOCTEXT("SyncNotCompatibleMessageWithoutContext",
			"Your editor version ({0}) is not compatible with the version that the latest revision was created in. Please update your editor."),
			FText::FromString(EditorVersion)
		);
		const FText NotCompatibleMessageWithContext = FText::Format(LOCTEXT("SyncNotCompatibleMessage",
			"Your editor version ({0}) is not compatible with the version that revision {1} was created in ({2}). Please update your editor."),
			FText::FromString(EditorVersion),
			SnapshotSequence,
			FText::FromString(RevisionVersion)
		);

		if (LoreSourceControlUtils::CanPromptUser())
		{
			TSharedRef<SMessageDialog> NotCompatibleDialog = SNew(SMessageDialog)
				.Title(NotCompatibleTitle)
				.Message(SnapshotSequence == 0 ? NotCompatibleMessage : NotCompatibleMessageWithContext)
				.Icon(FAppStyle::GetBrush("Icons.WarningWithColor.Large"))
				.Buttons({
					SMessageDialog::FButton(LOCTEXT("SyncNotCompatibleTitle_DismissText", "Dismiss"))
					.SetPrimary(true)
					});

			NotCompatibleDialog->ShowModal();
		}
		else
		{
			UE_LOGF(LogSourceControl, Warning, "%ls", *(SnapshotSequence == 0 ? NotCompatibleMessage : NotCompatibleMessageWithContext).ToString());
		}
	}

	void ShowNotOnBranchDialog(uint64 SnapshotSequence, const FString& SnapshotBranchId)
	{
		const FString LocalBranch = LoreSourceControlCached::GetLocalBranchName(InspectingProjectRepositoryRoot);
		const FString RevisionBranch = LoreSourceControlCached::GetBranchName(InspectingProjectRepositoryRoot, SnapshotBranchId);

		FText NotOnBranchTitle = LOCTEXT("SyncNotOnBranchTitle", "Revision branch not compatible");
		FText NotOnBranchMessage = FText::Format(LOCTEXT("SyncNotOnBranchMessage",
			"Revision {0} was created on a different branch ('{1}') than the branch you are currently working on ('{2}')."),
			SnapshotSequence,
			FText::FromString(RevisionBranch),
			FText::FromString(LocalBranch)
		);

		if (LoreSourceControlUtils::CanPromptUser())
		{
			TSharedRef<SMessageDialog> NotOnBranchDialog = SNew(SMessageDialog)
				.Title(NotOnBranchTitle)
				.Message(NotOnBranchMessage)
				.Icon(FAppStyle::GetBrush("Icons.WarningWithColor.Large"))
				.Buttons({
					SMessageDialog::FButton(LOCTEXT("SyncNotOnBranchTitle_DismissText", "Dismiss"))
					.SetPrimary(true)
					});

			NotOnBranchDialog->ShowModal();
		}
		else
		{
			UE_LOGF(LogSourceControl, Warning, "%ls", *NotOnBranchMessage.ToString());
		}
	}

public:
	virtual bool SwitchBranch(const FString& InBranchName) override
	{
		const bool bDebuggerPresent = FPlatformMisc::IsDebuggerPresent();
		if (FEngineAnalytics::IsAvailable() && !bDebuggerPresent)
		{
			TArray<FAnalyticsEventAttribute> Attributes;
			Attributes.Add(FAnalyticsEventAttribute(TEXT("Name"), TEXT("Inspect.Switch")));
			Attributes.Add(FAnalyticsEventAttribute(TEXT("SourceControlProvider"), SourceControlProviders::GetLoreProviderName()));

			FEngineAnalytics::GetProvider().RecordEvent(
				TEXT("Editor.Usage.RevisionControl.Branch"),
				Attributes
			);
		}

		return LoreSourceControlHandlers::BackupAndSwitchBranch(InspectingProjectRepositoryRoot, InBranchName);
	}

	virtual bool CanSwitchBranch(const FString& InBranchName) const override
	{
		return LoreSourceControlHandlers::CanSwitchBranch(InspectingProjectRepositoryRoot, InBranchName, nullptr);
	}

	virtual void InspectRepository(const FString& InRepositoryRoot) override
	{
		const bool bDebuggerPresent = FPlatformMisc::IsDebuggerPresent();
		if (FEngineAnalytics::IsAvailable() && !bDebuggerPresent)
		{
			TArray<FAnalyticsEventAttribute> Attributes;
			Attributes.Add(FAnalyticsEventAttribute(TEXT("Name"), TEXT("Inspect")));
			Attributes.Add(FAnalyticsEventAttribute(TEXT("SourceControlProvider"), SourceControlProviders::GetLoreProviderName()));

			FEngineAnalytics::GetProvider().RecordEvent(
				TEXT("Editor.Usage.RevisionControl.Project"),
				Attributes
			);
		}

		if (InspectingProjectRepositoryRoot != InRepositoryRoot)
		{
			InspectingProjectRepositoryRoot = InRepositoryRoot;
			InspectingBranchId = Helpers::GetLocalBranchId(InspectingProjectRepositoryRoot);
			InspectingBranchName = Helpers::GetBranchName(InspectingProjectRepositoryRoot, InspectingBranchId);
			InspectingBranchPoint = Helpers::GetBranchPoint(InspectingProjectRepositoryRoot, InspectingBranchId);
			Snapshots.Empty();
			bLastRevisionLoaded = false;
			bRevisionsPageRequested = false;
			Refresh();
			bInspectingBranchChanging = true;
		}
	}

	virtual void InspectBranch(const FString& InBranchName) override
	{
		const bool bDebuggerPresent = FPlatformMisc::IsDebuggerPresent();
		if (FEngineAnalytics::IsAvailable() && !bDebuggerPresent)
		{
			TArray<FAnalyticsEventAttribute> Attributes;
			Attributes.Add(FAnalyticsEventAttribute(TEXT("Name"), TEXT("Inspect")));
			Attributes.Add(FAnalyticsEventAttribute(TEXT("SourceControlProvider"), SourceControlProviders::GetLoreProviderName()));

			FEngineAnalytics::GetProvider().RecordEvent(
				TEXT("Editor.Usage.RevisionControl.Branch"),
				Attributes
			);
		}

		if (InspectingBranchName != InBranchName)
		{
			InspectingBranchId = Helpers::GetBranchId(InspectingProjectRepositoryRoot, InBranchName);
			InspectingBranchName = Helpers::GetBranchName(InspectingProjectRepositoryRoot, InspectingBranchId);
			InspectingBranchPoint = Helpers::GetBranchPoint(InspectingProjectRepositoryRoot, InspectingBranchId);
			Snapshots.Empty();
			bLastRevisionLoaded = false;
			bRevisionsPageRequested = false;
			Refresh();
			bInspectingBranchChanging = true;
		}
	}

private:
	void DoRefresh()
	{
		FLoreSourceControlModule& SourceControlModule = FLoreSourceControlModule::Get();
		FLoreSourceControlProvider& SourceControlProvider = SourceControlModule.GetProvider();
		if (SourceControlProvider.IsAvailable())
		{
			const FString LocalSnapshotId = SourceControlModule.GetClientInfo().GetLocalSnapshotId();
			if (LocalSnapshotId.Len() > 0)
			{
				// Snap back to the local branch before building the request: the pagination offset below comes from the old branch's snapshots.
				const FString LocalBranchId = Helpers::GetLocalBranchId(InspectingProjectRepositoryRoot);
				if (LocalBranchId != ProjectBranchId)
				{
					InspectingBranchId = LocalBranchId;
					InspectingBranchName = Helpers::GetBranchName(InspectingProjectRepositoryRoot, InspectingBranchId);
					InspectingBranchPoint = Helpers::GetBranchPoint(InspectingProjectRepositoryRoot, InspectingBranchId);
					Snapshots.Empty();
					bLastRevisionLoaded = false;
					bRevisionsPageRequested = false;
					bInspectingBranchChanging = true;
				}

				// Execute an FGetSubmittedChangelists operation to retrieve the list of changelists for the current project
				TSharedRef<FGetSubmittedChangelists> Operation = ISourceControlOperation::Create<FGetSubmittedChangelists>();

				// Turn local into UTC.
				const FTimespan UtcOffset = FDateTime::Now() - FDateTime::UtcNow();
				// Turn end date to time 23:59:59.999
				const FTimespan EndOfDayOffset = FTimespan::FromDays(1) - FTimespan::FromMilliseconds(1);

				const FDateTime UtcStartDate = (StartDate != FDateTime::MinValue()) ? StartDate.GetDate() - UtcOffset : StartDate;
				const FDateTime UtcEndDate = EndDate.GetDate() - UtcOffset + EndOfDayOffset;
				Operation->SetDateFromFilter(UtcStartDate);
				Operation->SetDateToFilter(UtcEndDate);

				if (bRevisionsPageRequested)
				{
					if (!Snapshots.IsEmpty())
					{
						Operation->SetPaginationRevisionOffset(Snapshots.Last()->Id);
					}
				}
				Operation->SetPaginationLimit(PAGE_SIZE);
				Operation->SetBranch(InspectingBranchId);

				bPollRequested = false;
				bPollInProgress = true;

				// Execute it asynchronously.
				SourceControlProvider.Execute(Operation, TArray<FString>{ InspectingProjectRepositoryRoot }, EConcurrency::Asynchronous,
					FSourceControlOperationComplete::CreateSPLambda(this,
						[this, InRepositoryRoot = InspectingProjectRepositoryRoot](const FSourceControlOperationRef& Operation, ECommandResult::Type Result)
						{
							bPollInProgress = false;
							bInspectingBranchChanging = false;

							OnSourceControlOperationComplete(Operation, Result, InRepositoryRoot);
						}
					)
				);
			}
		}
	}

public:
	virtual void Refresh() override
	{
		bPollRequested = true;
	}

	virtual void RequestAssetsForSnapshot(const FString& InRepositoryRoot, const FString& InRevision) override
	{
		if (FindAssetsForSnapshot(InRepositoryRoot, InRevision) != nullptr)
		{
			// Return cached version
			OnSourceControlSnapshotAssetsListMapChanged.Broadcast(InRepositoryRoot, InRevision);
			return;
		}

		// Retrieve Assets List
		TSharedRef<FLoreGetSnapshotFileList> Operation = ISourceControlOperation::Create<FLoreGetSnapshotFileList>();
		Operation->SetTargetSnapshot(FString(InRevision));
		Operation->SetTargetMetadataRequested(true);

		ISourceControlProvider& SourceControlProvider = ISourceControlModule::Get().GetProvider();
		if (SourceControlProvider.CanExecuteOperation(Operation))
		{
			// Execute operation asynchronously.
			SourceControlProvider.Execute(Operation, TArray<FString>{ InRepositoryRoot }, EConcurrency::Asynchronous,
				FSourceControlOperationComplete::CreateSPLambda(this,
					[this, InRepositoryRoot](const FSourceControlOperationRef& Operation, ECommandResult::Type Result)
					{
						OnSourceControlOperationComplete(Operation, Result, InRepositoryRoot);
					}
				)
			);
		}
		else
		{
			// Return an empty list
			AssetsForSnapshot.FindOrAdd(InRepositoryRoot).FindOrAdd(InRevision).Empty();
			OnSourceControlSnapshotAssetsListMapChanged.Broadcast(InRepositoryRoot, InRevision);
		}
	}

	virtual void RequestDateFilterChange(uint32 InDateFilter) override
	{
		check(DateFilters.Num() == 10);

		const FDateTime Today = FDateTime::Today();

		auto SubtractMonth =
			[](FDateTime Today, int32 Months) -> FDateTime
			{
				FDateTime Result = Today;
				for (int32 Index = 0; Index < Months; ++Index)
				{
					Result = Result - FTimespan::FromDays(FDateTime::DaysInMonth(Result.GetYear(), Result.GetMonth()));
				}
				return Result;
			};

		DateFilter = (InDateFilter < StaticCast<uint32>(DateFilters.Num())) ? InDateFilter : 0;

		switch (DateFilter)
		{
		case 0: // All time.
			EndDate = Today;
			StartDate = FDateTime::MinValue();
			break;
		case 1: // Last day.
			EndDate = Today;
			StartDate = Today - FTimespan::FromDays(1);
			break;
		case 2: // Last 2 days.
			EndDate = Today;
			StartDate = Today - FTimespan::FromDays(2);
			break;
		case 3: // Last 3 days.
			EndDate = Today;
			StartDate = Today - FTimespan::FromDays(3);
			break;
		case 4: // Last week.
			EndDate = Today;
			StartDate = Today - FTimespan::FromDays(7);
			break;
		case 5: // Last 2 weeks.
			EndDate = Today;
			StartDate = Today - FTimespan::FromDays(14);
			break;
		case 6: // Last month.
			EndDate = Today;
			StartDate = SubtractMonth(Today, 1);
			break;
		case 7: // Last 3 months.
			EndDate = Today;
			StartDate = SubtractMonth(Today, 3);
			break;
		case 8: // Last 6 months.
			EndDate = Today;
			StartDate = SubtractMonth(Today, 6);
			break;
		case 9: // Last year.
			EndDate = Today;
			StartDate = FDateTime::IsLeapYear(Today.GetYear())
				? Today - FTimespan::FromDays(366)
				: Today - FTimespan::FromDays(365);
			break;
		default:
			checkNoEntry();
			break;
		}

		bLastRevisionLoaded = false;
		Refresh();
	}

	const TSharedPtr<FLoreSourceControlSnapshotAssetsData> GetAssetForSnapshot(const FString& InRevision, const FString& InFile) const
	{
		const FString RepositoryRoot = LoreSourceControlUtils::FindRepositoryRoot(InFile);

		if (const TArray<TSharedPtr<FLoreSourceControlSnapshotAssetsData>>* Assets = FindAssetsForSnapshot(RepositoryRoot, InRevision))
		{
			if (const TSharedPtr<FLoreSourceControlSnapshotAssetsData>* Asset = Assets->FindByPredicate(
				[&InFile](const TSharedPtr<FLoreSourceControlSnapshotAssetsData>& Item) { return Item->AbsoluteFilePath == InFile; }))
			{
				return *Asset;
			}
		}

		return TSharedPtr<FLoreSourceControlSnapshotAssetsData>();
	}

	virtual const TArray<TSharedPtr<FLoreSourceControlSnapshotAssetsData>>& GetAssetsForSnapshot(const FString& InRepositoryRoot, const FString& InRevision) override
	{
		const TArray<TSharedPtr<FLoreSourceControlSnapshotAssetsData>>* Assets = FindAssetsForSnapshot(InRepositoryRoot, InRevision);
		if (ensure(Assets != nullptr))
		{
			return *Assets;
		}

		static TArray<TSharedPtr<FLoreSourceControlSnapshotAssetsData>> Dummy;
		return Dummy;
	}

	virtual uint32 GetNumAssetsForSnapshot(const FString& InRepositoryRoot, const FString& InRevision) override
	{
		if (const TArray<TSharedPtr<FLoreSourceControlSnapshotAssetsData>>* Assets = FindAssetsForSnapshot(InRepositoryRoot, InRevision))
		{
			return Assets->Num();
		}
		return 0;
	}

	virtual uint64 GetNumBytesForSnapshot(const FString& InRepositoryRoot, const FString& InRevision) override
	{
		// Is it already cached?
		if (const TMap<FString, uint64>* RepositoryBytes = BytesForSnapshot.Find(InRepositoryRoot))
		{
			if (const uint64* Bytes = RepositoryBytes->Find(InRevision))
			{
				return *Bytes;
			}
		}

		// Snapshots only holds the inspected repository's revisions, so their sizes cannot answer for another one.
		if (InRepositoryRoot == InspectingProjectRepositoryRoot)
		{
			// Is the number of bytes provided on the revision information?
			TSharedPtr<FLoreSourceControlBranchHistoryData>* SnapshotPtr = Snapshots.FindByPredicate(
				[InRevision](TSharedPtr<FLoreSourceControlBranchHistoryData> Item) { return Item->Id == InRevision; }
			);
			if (SnapshotPtr != nullptr)
			{
				uint64 NumBytes = (*SnapshotPtr)->Size;
				if (NumBytes > 0)
				{
					return BytesForSnapshot.FindOrAdd(InRepositoryRoot).Add(InRevision, NumBytes);
				}
			}
		}

		// Is the number of bytes calculated from the assets information?
		if (const TArray<TSharedPtr<FLoreSourceControlSnapshotAssetsData>>* Assets = FindAssetsForSnapshot(InRepositoryRoot, InRevision))
		{
			uint64 NumBytes = 0;
			for (const TSharedPtr<FLoreSourceControlSnapshotAssetsData>& Asset : *Assets)
			{
				if (Asset->State == EAssetState::Modified || Asset->State == EAssetState::Added)
				{
					NumBytes += Asset->Size;
				}
			}
			return BytesForSnapshot.FindOrAdd(InRepositoryRoot).Add(InRevision, NumBytes);
		}

		return 0;
	}

	virtual uint32 GetNumDateFilters() override
	{
		return DateFilters.Num();
	}

	bool FetchRevisionsToSkip(const FString& InRepositoryRoot, TArray<TSharedPtr<FLoreSourceControlBranchHistoryData>>& OutSnapshots)
	{
		OutSnapshots.Reset();

		if (InRepositoryRoot == InspectingProjectRepositoryRoot)
		{
			const uint64 LocalSnapshotSequence = Helpers::GetLocalSnapshotSequence(InRepositoryRoot);
			OutSnapshots.Append(
				Snapshots.FilterByPredicate([LocalSnapshotSequence](const TSharedPtr<FLoreSourceControlBranchHistoryData>& Element)
				{
					return Element->Sequence > LocalSnapshotSequence;
				})
			);
			return true;
		}
		else
		{
			// Synchronously retrieves the revisions restoring InRepositoryRoot would skip
			const uint64 LocalSnapshotSequence = Helpers::GetLocalSnapshotSequence(InRepositoryRoot);
			const uint64 LatestSnapshotSequence = Helpers::GetLatestSnapshotSequence(InRepositoryRoot);
			if (LatestSnapshotSequence <= LocalSnapshotSequence)
			{
				return true;
			}

			const FString BranchId = Helpers::GetLocalBranchId(InRepositoryRoot);
			const int32 PaginationLimit = static_cast<int32>(LatestSnapshotSequence - LocalSnapshotSequence);

			// Sequence numbers jump whenever a check-in merges a personal branch, so the range is only an upper bound
			// on how many revisions it holds. Asking for the whole of it in one request overshoots, never falls short.
			TSharedRef<FGetSubmittedChangelists> Operation = ISourceControlOperation::Create<FGetSubmittedChangelists>();
			Operation->SetBranch(BranchId);
			Operation->SetPaginationLimit(PaginationLimit);
			if (FLoreSourceControlModule::Get().GetProvider().Execute(Operation, TArray<FString>{ InRepositoryRoot }) != ECommandResult::Succeeded)
			{
				return false;
			}

			Helpers::BuildBranchHistoryData(Operation->GetSubmittedChangelists(), BranchId, Helpers::GetLocalBranchPoint(InRepositoryRoot), /*InNumSkippedChangelists=*/0, OutSnapshots);

			OutSnapshots.RemoveAll([LocalSnapshotSequence](const TSharedPtr<FLoreSourceControlBranchHistoryData>& Element)
				{
					return Element->Sequence <= LocalSnapshotSequence;
				});

			return true;
		}
	}

	/** Returns the cached assets for a snapshot of a repository, or null when they have not been retrieved. */
	const TArray<TSharedPtr<FLoreSourceControlSnapshotAssetsData>>* FindAssetsForSnapshot(const FString& InRepositoryRoot, const FString& InRevision) const
	{
		const TMap<FString, TArray<TSharedPtr<FLoreSourceControlSnapshotAssetsData>>>* RepositoryAssets = AssetsForSnapshot.Find(InRepositoryRoot);
		return RepositoryAssets != nullptr ? RepositoryAssets->Find(InRevision) : nullptr;
	}

	void OnSourceControlOperationComplete(const FSourceControlOperationRef& InOperation, ECommandResult::Type InResult, const FString& InRepositoryRoot)
	{
		// A file list is keyed by revision, so it stands on its own and pickers request it for repositories
		// other than the inspected one. Everything else below refreshes the inspected repository's own state.
		if (InRepositoryRoot != InspectingProjectRepositoryRoot && InOperation->GetName() != TEXT("GetSnapshotFileList"))
		{
			return;
		}

		if (InOperation->GetName() == TEXT("GetSubmittedChangelists"))
		{
			if (!bRevisionsPageRequested)
			{
				Snapshots.Empty();
			}

			TSharedRef<FGetSubmittedChangelists, ESPMode::ThreadSafe> Operation = StaticCastSharedRef<FGetSubmittedChangelists>(InOperation);

			ProjectBranchId = Helpers::GetLocalBranchId(InspectingProjectRepositoryRoot);
			ProjectBranchName = Helpers::GetLocalBranchName(InspectingProjectRepositoryRoot);
			ProjectBranchPoint = Helpers::GetLocalBranchPoint(InspectingProjectRepositoryRoot);
			ProjectSnapshotId = Helpers::GetLocalSnapshotId(InspectingProjectRepositoryRoot);
			ProjectSnapshotSequence = Helpers::GetLocalSnapshotSequence(InspectingProjectRepositoryRoot);
			ProjectLatestSnapshotId = Helpers::GetLatestSnapshotId(InspectingProjectRepositoryRoot);
			ProjectLatestSnapshotSequence = Helpers::GetLatestSnapshotSequence(InspectingProjectRepositoryRoot);
			ProjectNumConflicts = Helpers::GetNumConflictsRemaining();

			// The operation is keyed by branch id. Resolve id, name and point from it.
			FString Branch = Operation->GetBranch();
			if (Branch.IsEmpty())
			{
				Branch = ProjectBranchId;
			}

			InspectingBranchId = Helpers::GetBranchId(InspectingProjectRepositoryRoot, Branch);
			InspectingBranchName = Helpers::GetBranchName(InspectingProjectRepositoryRoot, InspectingBranchId);
			InspectingBranchPoint = Helpers::GetBranchPoint(InspectingProjectRepositoryRoot, InspectingBranchId);

			const TArray<FSourceControlChangelistRef>& SubmittedChangelists = Operation->GetSubmittedChangelists();
			if (SubmittedChangelists.Num() != 0)
			{
				const int32 NumSkippedChangelists = bRevisionsPageRequested ? 1 : 0;
				Helpers::BuildBranchHistoryData(SubmittedChangelists, InspectingBranchId, InspectingBranchPoint, NumSkippedChangelists, Snapshots);
			}

			const bool bShortPage = SubmittedChangelists.Num() < PAGE_SIZE;
			const bool bAtInitialRevision = !Snapshots.IsEmpty() && (Snapshots.Last()->Id == InspectingBranchPoint || Snapshots.Last()->Sequence == 1);
			bLastRevisionLoaded = bShortPage || bAtInitialRevision;
			bRevisionsPageRequested = false;
			OnSourceControlBranchHistoryChanged.Broadcast(Snapshots);
		}
		else if (InOperation->GetName() == TEXT("GetSnapshotFileList"))
		{
			TSharedRef<FLoreGetSnapshotFileList, ESPMode::ThreadSafe> Operation = StaticCastSharedRef<FLoreGetSnapshotFileList>(InOperation);
			TArray<FLoreSourceControlAssetRef> Assets = Operation->GetAssetsList();

			TArray<TSharedPtr<FLoreSourceControlSnapshotAssetsData>>& RequestedAssets =
				AssetsForSnapshot.FindOrAdd(InRepositoryRoot).FindOrAdd(Operation->GetTargetSnapshot());
			RequestedAssets.Empty();

			if (Assets.Num() != 0)
			{
				for (const FLoreSourceControlAssetRef& Item : Assets)
				{
					TSharedPtr<FLoreSourceControlSnapshotAssetsData> Asset = MakeShared<FLoreSourceControlSnapshotAssetsData>();
					Asset->AssetName = Item->AssetName.IsEmpty() ? FPaths::GetCleanFilename(Item->FilePath) : Item->AssetName;
					Asset->AssetClass = Item->AssetClass;
					Asset->RelativeFilePath = Item->FilePath;
					Asset->AbsoluteFilePath = FPaths::Combine(InRepositoryRoot, Item->FilePath);
					Asset->State = EAssetState::Unknown;
					if (Item->SnapshotState == TEXT("add"))
					{
						Asset->State = EAssetState::Added;
					}
					else if (Item->SnapshotState == TEXT("removed"))
					{
						Asset->State = EAssetState::Removed;
					}
					else if (Item->SnapshotState == TEXT("modified"))
					{
						Asset->State = EAssetState::Modified;
					}
					else
					{
						checkNoEntry();
					}
					Asset->Size = Item->Size;

					RequestedAssets.Add(Asset);
				}
			}

			RequestedAssets.Sort(
				[](TSharedPtr<FLoreSourceControlSnapshotAssetsData> AssetA, TSharedPtr<FLoreSourceControlSnapshotAssetsData> AssetB)
				{
					if (AssetA->AssetClass.IsEmpty() && !AssetB->AssetClass.IsEmpty())
					{
						return true;
					}
					if (AssetB->AssetClass.IsEmpty() && !AssetA->AssetClass.IsEmpty())
					{
						return false;
					}

					return AssetA->AssetName < AssetB->AssetName;
				}
			);

			OnSourceControlSnapshotAssetsListMapChanged.Broadcast(InRepositoryRoot, Operation->GetTargetSnapshot());
		}
	}

	virtual FString GetLocalRepositoryRoot() const override
	{
		return ProjectRepositoryRoot;
	}

	virtual FString GetLocalBranchId() const override
	{
		return ProjectBranchId;
	}

	virtual FString GetLocalBranchName() const override
	{
		return ProjectBranchName;
	}

	virtual FString GetLocalBranchPoint() const override
	{
		return ProjectBranchPoint;
	}

	virtual FString GetInspectingRepositoryRoot() const override
	{
		return InspectingProjectRepositoryRoot;
	}

	virtual FString GetInspectingBranchId() const override
	{
		return InspectingBranchId;
	}

	virtual FString GetInspectingBranchName() const override
	{
		return InspectingBranchName;
	}

	virtual FString GetInspectingBranchPoint() const override
	{
		return InspectingBranchPoint;
	}

	virtual TArray<FString> GetRepositoryRoots() const override
	{
		return RepositoryPaths;
	}

	virtual TArray<FString> GetBranchNames() const override
	{
		const TArray<FLoreSourceControlBranchRef>& Branches = LoreSourceControlCached::GetBranches(InspectingProjectRepositoryRoot);

		TArray<FString> BranchNames;
		BranchNames.Reserve(Branches.Num());
		for (const FLoreSourceControlBranchRef& Branch : Branches)
		{
			const bool bIsPersonalBranch = Helpers::IsPersonalBranch(InspectingProjectRepositoryRoot, Branch->Id);
			const bool bIsArchivedBranch = Branch->bDeletedRemote;
			if (!bIsPersonalBranch && !bIsArchivedBranch)
			{
				BranchNames.Add(Branch->Name);
			}
		}
		Algo::Sort(BranchNames);
		return BranchNames;
	}

	virtual FString GetLocalSnapshotId() const override
	{
		return ProjectSnapshotId;
	}

	virtual FString GetLatestSnapshotId() const override
	{
		return ProjectLatestSnapshotId;
	}

	virtual uint64 GetLocalSnapshotSequence(const FString& InRepositoryRoot) const override
	{
		// The cached value tracks the inspected repository, so any other one has to be asked directly.
		return InRepositoryRoot == InspectingProjectRepositoryRoot ? ProjectSnapshotSequence : Helpers::GetLocalSnapshotSequence(InRepositoryRoot);
	}

	virtual uint64 GetLatestSnapshotSequence() const override
	{
		return ProjectLatestSnapshotSequence;
	}
	
	virtual uint32 GetSelectedDateFilter() const override
	{
		return DateFilter;
	}

	virtual FString GetBranchName(const FString& InBranch) override
	{
		return Helpers::GetBranchName(InspectingProjectRepositoryRoot, InBranch);
	}

	virtual FString GetParentBranchId(const FString& InBranch) override
	{
		return Helpers::GetParentBranchId(InspectingProjectRepositoryRoot, InBranch);
	}

	virtual FString GetBranchCreatorName(const FString& InBranch) override
	{
		const FLoreSourceControlBranchPtr Branch = Helpers::FindCachedBranch(InspectingProjectRepositoryRoot, InBranch);
		if (Branch.IsValid() && !Branch->CreatedBy.IsEmpty())
		{
			return Branch->CreatedBy;
		}
		return NSLOCTEXT("LoreSourceControl", "DefaultUser", "[Unknown user]").ToString();
	}

	virtual FString GetBranchCreatorId(const FString& InBranch) override
	{
		const FLoreSourceControlBranchPtr Branch = Helpers::FindCachedBranch(InspectingProjectRepositoryRoot, InBranch);
		return Branch.IsValid() ? Branch->CreatedById : FString();
	}

	virtual FString GetBranchRemoteHead(const FString& InBranch) override
	{
		return Helpers::GetBranchRemoteHead(InspectingProjectRepositoryRoot, InBranch);
	}

	virtual int32 GetNumConflictsRemaining() const override
	{
		return Helpers::GetNumConflictsRemaining();
	}

	virtual bool IsRewound() override
	{
		return FLoreSourceControlModule::Get().GetClientInfo().IsLocalRewound(InspectingProjectRepositoryRoot);
	}

	virtual bool IsRepositoryRewound(const FString& InRepositoryRoot) const override
	{
		return FLoreSourceControlModule::Get().GetClientInfo().IsLocalRewound(InRepositoryRoot);
	}

	virtual bool IsRepositoryModified(const FString& InRepositoryRoot) const override
	{
		return LoreSourceControlCached::GetLocalFileChanges(InRepositoryRoot) > 0;
	}

	virtual bool IsBranchSnapshotsLoading() const override
	{
		return bInspectingBranchChanging;
	}

	virtual bool IsBoundarySnapshot(const FString& InRevision) override
	{
		TSharedPtr<FLoreSourceControlBranchHistoryData>* CurrentSnapshot = Snapshots.FindByPredicate([InRevision](const TSharedPtr<FLoreSourceControlBranchHistoryData>& Item)
			{
				return Item->Id == InRevision;
			});

		if (CurrentSnapshot == nullptr || (*CurrentSnapshot)->bIsSkipped)
		{
			return false;
		}

		const uint64 Sequence = (*CurrentSnapshot)->Sequence;
		FLoreSourceControlBranchHistoryData* PreviousSnapshot = nullptr;
		FLoreSourceControlBranchHistoryData* NextSnapshot = nullptr;

		for (const TSharedPtr<FLoreSourceControlBranchHistoryData>& Snapshot : Snapshots)
		{
			// Look for biggest value bellow Sequence
			if (Snapshot->Sequence < Sequence)
			{
				if (PreviousSnapshot == nullptr || Snapshot->Sequence > PreviousSnapshot->Sequence)
				{
					PreviousSnapshot = Snapshot.Get();
				}
			}

			// Look for smallest value above Sequence
			if (Snapshot->Sequence > Sequence)
			{
				if (NextSnapshot == nullptr || Snapshot->Sequence < NextSnapshot->Sequence)
				{
					NextSnapshot = Snapshot.Get();
				}
			}
		}

		if (PreviousSnapshot != nullptr && PreviousSnapshot->bIsSkipped)
		{
			return true;
		}

		if (NextSnapshot != nullptr && NextSnapshot->bIsSkipped)
		{
			return true;
		}

		return false;
	}

	virtual FString GetAssetType(const FString& InAssetClass) override
	{
		if (!AssetTypesForAssetClasses.Contains(InAssetClass))
		{
			FString AssetTypeDisplayName = InAssetClass;

			FTopLevelAssetPath AssetClassPath(InAssetClass);
			if (UClass* AssetClassInstance = FindObject<UClass>(AssetClassPath))
			{
				// Name of the class.
				AssetTypeDisplayName = AssetClassInstance->GetName();

				// Name of the asset definition for that class.
				if (UAssetDefinitionRegistry* AssetDefinitionRegistry = UAssetDefinitionRegistry::Get())
				{
					const UAssetDefinition* AssetDefinition = AssetDefinitionRegistry->GetAssetDefinitionForClass(AssetClassInstance);
					if (AssetDefinition)
					{
						AssetTypeDisplayName = AssetDefinition->GetAssetDisplayName().ToString();
					}
				}
			}

			AssetTypesForAssetClasses.Add(InAssetClass, AssetTypeDisplayName);
			return AssetTypeDisplayName;
		}

		return *AssetTypesForAssetClasses.Find(InAssetClass);
	}

	virtual FText GetDateFilterText(uint32 InDateFilter) override
	{
		const uint32 DateFilterCount = StaticCast<uint32>(DateFilters.Num());
		if (InDateFilter < DateFilterCount)
		{
			return DateFilters[InDateFilter];
		}
		else
		{
			return FText::GetEmpty();
		}
	}

	virtual bool RequestNextRevisionsPage() override
	{
		// Do not request any more revisions when we have reached
		// - the branching point or
		// - the very first commit in the repository or
		// - a page is shorter than PAGE_SIZE
		if (bLastRevisionLoaded)
		{
			return false;
		}

		if (!Snapshots.IsEmpty() && InspectingBranchPoint != Snapshots.Last()->Id && Snapshots.Last()->Sequence > 1)
		{
			bRevisionsPageRequested = true;
			Refresh();
			return true;
		}

		return false;
	}

	virtual bool IsCheckInChangesAllowed() override
	{
		// If there are any interactive tools active, we do not want to allow source control
		// operations as a (possible) world reload could cause loss of work-in-progress.
		// 
		// Piggy-back on the CanAutoSave method here, which checks exactly that for relevant
		// editor modes.
		return GLevelEditorModeTools().CanAutoSave();
	}

	virtual bool IsSyncLatestAllowed() override
	{
		return GLevelEditorModeTools().CanAutoSave();
	}

	virtual bool IsRestoreAsLatestAllowed() override
	{
		return GLevelEditorModeTools().CanAutoSave();
	}

public:
	virtual bool FocusViewport(const FString& File) override
	{
		return FLoreSourceControlModule::Get().GetFocus().FocusViewport(File);
	}

	virtual bool FocusContentBrowser(const FString& File) override
	{
		return FLoreSourceControlModule::Get().GetFocus().FocusContentBrowser(File);
	}

	virtual bool FocusReferenceViewer(const FString& File) override
	{
		return FLoreSourceControlModule::Get().GetFocus().FocusReferenceViewer(File);
	}

	virtual bool FocusHistoryViewer(const FString& File) override
	{
		return FLoreSourceControlModule::Get().GetFocus().FocusHistoryViewer(File);
	}

	virtual bool IsFocusableInViewport(const FString& File) const override
	{
		return FLoreSourceControlModule::Get().GetFocus().IsFocusableInViewport(File);
	}

	virtual bool IsFocusableInContentBrowser(const FString& File) const override
	{
		return FLoreSourceControlModule::Get().GetFocus().IsFocusableInContentBrowser(File);
	}

	virtual bool IsFocusableInReferenceViewer(const FString& File) const override
	{
		return FLoreSourceControlModule::Get().GetFocus().IsFocusableInReferenceViewer(File);
	}

	virtual bool IsFocusableInHistoryViewer(const FString& File) const override
	{
		return FLoreSourceControlModule::Get().GetFocus().IsFocusableInHistoryViewer(File);
	}

public:
	virtual bool DiffAgainstPreviousRevision(const FString& File, const FString& RevisionId) override
	{
		const TSharedPtr<FLoreSourceControlSnapshotAssetsData> Asset = GetAssetForSnapshot(RevisionId, File);
		const EAssetState AssetState = Asset.IsValid() ? Asset->State : EAssetState::Unknown;

		// An asset this revision added has nothing preceding it, and one it removed holds nothing at the revision itself.
		const FString OldRevisionId = AssetState == EAssetState::Added ? FString() : DiffHelpers::GetRevisionParentId(Snapshots, RevisionId);
		const FString NewRevisionId = AssetState == EAssetState::Removed ? FString() : RevisionId;

		DiffHelpers::DiffRevisions(Snapshots, File, OldRevisionId, FString(), NewRevisionId);
		return true;
	}

	virtual bool DiffAgainstWorkspace(const FString& File, const FString& RevisionId) override
	{
		const TSharedPtr<FLoreSourceControlSnapshotAssetsData> Asset = GetAssetForSnapshot(RevisionId, File);
		const EAssetState AssetState = Asset.IsValid() ? Asset->State : EAssetState::Unknown;

		// An asset this revision removed holds nothing at the revision, leaving the workspace copy as the only side.
		const bool bRemoved = Asset.IsValid() && AssetState == EAssetState::Removed;

		DiffHelpers::DiffRevisions(Snapshots, File, bRemoved ? FString() : RevisionId, File, FString());
		return true;
	}

	virtual bool IsDiffableAgainstPreviousRevision(const FString& File, const FString& RevisionId) const override
	{
		const TSharedPtr<FLoreSourceControlSnapshotAssetsData> Asset = GetAssetForSnapshot(RevisionId, File);
		if (!Asset.IsValid())
		{
			return false;
		}

		const bool bTooBig = Asset->Size > DiffHelpers::MaxDiffDownloadSize;
		if (bTooBig)
		{
			return false;
		}

		return true;
	}

	virtual bool IsDiffableAgainstWorkspace(const FString& File, const FString& RevisionId) const override
	{
		const TSharedPtr<FLoreSourceControlSnapshotAssetsData> Asset = GetAssetForSnapshot(RevisionId, File);
		if (!Asset.IsValid())
		{
			return false;
		}

		const bool bTooBig = Asset->Size > DiffHelpers::MaxDiffDownloadSize;
		if (bTooBig)
		{
			return false;
		}

		const bool bRemoved = Asset->State == EAssetState::Removed;
		const bool bExists = FPaths::FileExists(File);
		return !bRemoved || bExists;
	}

public:
	virtual FDelegateHandle RegisterSourceControlBranchHistoryChanged(const FLoreSourceControlBranchHistoryChanged::FDelegate& SourceControlBranchHistoryChanged) override
	{
		return OnSourceControlBranchHistoryChanged.Add(SourceControlBranchHistoryChanged);
	}

	virtual FDelegateHandle RegisterSourceControlSnapshotAssetsListMapChanged(const FLoreSourceControlSnapshotAssetsListMapChanged::FDelegate& SourceControlSnapshotAssetsListMapChanged) override
	{
		return OnSourceControlSnapshotAssetsListMapChanged.Add(SourceControlSnapshotAssetsListMapChanged);
	}

	virtual void UnregisterSourceControlBranchHistoryChanged(FDelegateHandle Handle) override
	{
		OnSourceControlBranchHistoryChanged.Remove(Handle);
	}

	virtual void UnregisterSourceControlSnapshotAssetsListMapChanged(FDelegateHandle Handle) override
	{
		OnSourceControlSnapshotAssetsListMapChanged.Remove(Handle);
	}

private:
	/** Revision history page size */
	const int32 PAGE_SIZE = 50;

	/** The list of snapshots */
	TArray<TSharedPtr<FLoreSourceControlBranchHistoryData>> Snapshots;

	/** For notifying when the branch history is changed */
	FLoreSourceControlBranchHistoryChanged OnSourceControlBranchHistoryChanged;

	/** For notifying when the snapshot asset data is changed */
	FLoreSourceControlSnapshotAssetsListMapChanged OnSourceControlSnapshotAssetsListMapChanged;

	/** For receiving notifications about new snapshots */
	FDelegateHandle NewSnapshotDelegateHandle;

	/** For receiving notifications about state changes */
	FDelegateHandle StateChangedDelegateHandle;

	/** The Tick handle */
	FTSTicker::FDelegateHandle TickHandle;

	/** Cached lists of affected assets, per repository then per snapshot. Revision ids can collide across repositories. */
	TMap<FString, TMap<FString, TArray<TSharedPtr<FLoreSourceControlSnapshotAssetsData>>>> AssetsForSnapshot;

	/** Cached numbers of affected bytes, per repository then per snapshot */
	TMap<FString, TMap<FString, uint64>> BytesForSnapshot;

	/** A cached map associating the asset type to each asset class */
	TMap<FString, FString> AssetTypesForAssetClasses;

	/** A cached array of projects */
	TArray<FString> ProjectPaths;

	/** A cached array of repositories */
	TArray<FString> RepositoryPaths;

	/** The date filters to display in the Combo Box */
	TArray<FText> DateFilters;

	/** Initial date to use for filtering the snapshots list */
	FDateTime StartDate;

	/** Final date to use for filtering the snapshots list */
	FDateTime EndDate;

	/** The current / inspecting project repository root */
	FString ProjectRepositoryRoot;
	FString InspectingProjectRepositoryRoot;

	/** The current / latest snapshot ids */
	FString ProjectSnapshotId;
	FString ProjectLatestSnapshotId;

	/** The current / latest snapshot sequences */
	uint64 ProjectSnapshotSequence = 0;
	uint64 ProjectLatestSnapshotSequence = 0;

	/** The current number of conflicts */
	int32  ProjectNumConflicts = 0;

	/** The current / inspecting branch */
	FString ProjectBranchId;
	FString InspectingBranchId;

	/** The current / inspecting branch name */
	FString ProjectBranchName;
	FString InspectingBranchName;

	/** The current / inspecting branch point */
	FString ProjectBranchPoint;
	FString InspectingBranchPoint;

	/** The active date filter */
	uint32 DateFilter = 0;

	/** Flags */
	bool bInitialized = false;
	bool bPollRequested = false;
	bool bPollInProgress = false;
	bool bMenuInProgress = false;
	bool bInspectingBranchChanging = false;
	bool bRevisionsPageRequested = false;
	bool bLastRevisionLoaded = false;
};

TSharedRef<ILoreSourceControlBranchHistoryController> LoreSourceControlBranchHistoryController::Get()
{
	static TSharedPtr<FLoreSourceControlBranchHistoryController> Controller = MakeShared<FLoreSourceControlBranchHistoryController>();
	return Controller.ToSharedRef();
}

#undef LOCTEXT_NAMESPACE