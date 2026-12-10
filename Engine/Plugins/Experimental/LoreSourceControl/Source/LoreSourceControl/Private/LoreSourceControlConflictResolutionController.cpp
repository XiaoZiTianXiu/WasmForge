// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "LoreSourceControlConflictResolutionController.h"
#include "LoreSourceControlProvider.h"
#include "LoreSourceControlModule.h"
#include "LoreSourceControlSchema.h"
#include "LoreSourceControlUtils.h"
#include "LoreSourceControlCached.h"
#include "SourceControlWindows.h"
#include "SourceControlHelpers.h"
#include "SourceControlOperations.h"
#include "ISourceControlModule.h"
#include "AssetToolsModule.h"
#include "FileHelpers.h"
#include "DiffUtils.h"
#include "Async/ParallelFor.h"
#include "Dialogs/Dialogs.h"
#include "HAL/PlatformFileManager.h"
#include "HAL/FileManager.h"
#include "Misc/FileHelper.h"

DEFINE_LOG_CATEGORY_STATIC(LogLoreConflictResolution, Log, All);

#define LOCTEXT_NAMESPACE "LoreSourceControlConflictResolutionController"

static UObject* GetAssetObject(const FString& InOriginalFile, const FString& InConflictFile, const FString& InRevisionId)
{
	IFileManager::Get().MakeDirectory(*FPaths::DiffDir(), true);

	const FString FileId = FPaths::MakeValidFileName(InRevisionId);
	const FString FileTemp = FPaths::ConvertRelativePathToFull(
		FString::Printf(TEXT("%stemp-%s-%s"), *FPaths::DiffDir(), *FileId, *FPaths::GetCleanFilename(InOriginalFile))
	);

	if (!FPaths::FileExists(FileTemp))
	{
		if (!FPlatformFileManager::Get().GetPlatformFile().CopyFile(*FileTemp, *InConflictFile))
		{
			return nullptr;
		}
	}

	const FPackagePath PathOriginal = FPackagePath::FromLocalPath(InOriginalFile);
	const FPackagePath PathTemp = FPackagePath::FromLocalPath(FileTemp);

	if (UPackage* Package = DiffUtils::LoadPackageForDiff(PathTemp, PathOriginal))
	{
		const FString AssetName = FPaths::GetBaseFilename(InOriginalFile);
		if (UObject* Asset = FindObject<UObject>(Package, *AssetName))
		{
			return Asset;
		}
		else
		{
			return Package->FindAssetInPackage();
		}
	}

	return nullptr;
}

static UObject* GetAssetObjectMine(const FString& InFile, const FString& InRevisionId)
{
	const FString FileConflict = LoreSourceControlUtils::GetConflictFilePathMine(InFile);
	return GetAssetObject(InFile, FileConflict, InRevisionId);
}

static UObject* GetAssetObjectTheirs(const FString& InFile, const FString& InRevisionId)
{
	const FString FileConflict = LoreSourceControlUtils::GetConflictFilePathTheirs(InFile);
	return GetAssetObject(InFile, FileConflict, InRevisionId);
}

class FLoreSourceControlConflictResolutionController : public ILoreSourceControlConflictResolutionController
{
public:
	FLoreSourceControlConflictResolutionController()
	{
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

	virtual ~FLoreSourceControlConflictResolutionController()
	{
		if (FLoreSourceControlModule* Module = FLoreSourceControlModule::TryGet())
		{
			Module->GetProvider().UnregisterSourceControlStateChanged_Handle(SourceControlStateChangedDelegateHandle);
		}

		SourceControlStateChangedDelegateHandle.Reset();

		FTSTicker::RemoveTicker(TickHandle);
		TickHandle.Reset();
	}

public:
	void Tick()
	{
		if (!bInitialized)
		{
			// When the source control state changes, refresh the list of conflicts.
			FLoreSourceControlProvider& Provider = FLoreSourceControlModule::Get().GetProvider();
			SourceControlStateChangedDelegateHandle = Provider.RegisterSourceControlStateChanged_Handle(
				FSourceControlStateChanged::FDelegate::CreateSPLambda(this,
					[this]()
					{
						Refresh();
					}
				)
			);

			bInitialized = true;
		}

		// When connected to a new project, retrieve the full list of conflicts.
		const FString SourceControlProjectDir = LoreSourceControlUtils::GetSourceControlProjectDir();
		if (ProjectDirectory != SourceControlProjectDir)
		{
			// Set new project directory.
			ProjectDirectory = SourceControlProjectDir;

			// Reset caches.
			Conflicts.Empty();
			SourceFileHashes.Empty();

			// Refresh view after clearing the caches.
			Refresh();
		}
	}

	virtual void Refresh() override
	{
		check(IsInGameThread());

		FLoreSourceControlProvider& Provider = FLoreSourceControlModule::Get().GetProvider();

		// Get list of conflicts.
		TArray<FSourceControlStateRef> States;
		Provider.GetState(Provider.GetCachedConflictsRemaining(), States, EStateCacheUsage::Use);

		// Build new conflicts container, re-using data from existing container.
		TMap<FString, TSharedPtr<FLoreSourceControlConflictData>> CurrentConflicts;
		for (const FSourceControlStateRef& State : States)
		{
			const FString& Filename = State->GetFilename();

			if (TSharedPtr<FLoreSourceControlConflictData>* ConflictData = Conflicts.Find(Filename))
			{
				// Re-use existing data.
				CurrentConflicts.Add(Filename, *ConflictData);
			}
			else
			{
				// Create new nullptr entry.
				CurrentConflicts.Add(Filename, TSharedPtr<FLoreSourceControlConflictData>());
			}
		}

		// Populate the array using multiple threads doing I/O.
		ParallelFor(States.Num(),
			[this, &CurrentConflicts, &States] (int32 Index)
			{
				FLoreSourceControlStateRef LoreState = StaticCastSharedRef<FLoreSourceControlState>(States[Index]);
				
				TSharedPtr<FLoreSourceControlConflictData>& Data = CurrentConflicts[LoreState->GetFilename()];
				if (Data.IsValid())
				{
					// Update existing data using LoreState information, which could have changed.
					GatherStateData(Data, LoreState);
				}
				else
				{
					// Create data for new entry and populate it using LoreState and disk information.
					Data = MakeShared<FLoreSourceControlConflictData>();
					Data->FileName = LoreState->GetFilename();

					GatherStateData(Data, LoreState);
					GatherRevisionData(Data);
					GatherMergeableData(Data, LoreState);
				}
			}
		);

		// Apply new container.
		Swap(Conflicts, CurrentConflicts);

		// Broadcast the result.
		TArray<TSharedPtr<FLoreSourceControlConflictData>> Items;
		Conflicts.GenerateValueArray(Items);
		OnSourceControlConflictsChanged.Broadcast(Items);
	}

	virtual void Confirm(const FLoreSourceControlConflictsOperationCompleted& InOperationCompleteDelegate /* = FLoreSourceControlConflictsOperationCompleted() */) override
	{
		FLoreSourceControlProvider& Provider = FLoreSourceControlModule::Get().GetProvider();

		// Gather files to identify the repositories that require conflict resolution.
		TArray<FString> Files;
		Conflicts.GetKeys(Files);

		ensureMsgf(Files.Num() > 0, TEXT("This should not happen."));

		// First conclude conflict resolution.
		Provider.Execute(ISourceControlOperation::Create<FResolveComplete>(), Files, EConcurrency::Asynchronous,
			FSourceControlOperationComplete::CreateSPLambda(this,
				[InOperationCompleteDelegate](const FSourceControlOperationRef& Operation, ECommandResult::Type Result)
				{
					if (Result == ECommandResult::Succeeded)
					{
						InOperationCompleteDelegate.ExecuteIfBound(EConflictOperationResult::Succeeded);
					}
					else if (Result == ECommandResult::Cancelled)
					{
						InOperationCompleteDelegate.ExecuteIfBound(EConflictOperationResult::Cancelled);
					}
					else if (Result == ECommandResult::Failed)
					{
						InOperationCompleteDelegate.ExecuteIfBound(EConflictOperationResult::Failed);
					}
				}
			)
		);

		// Reset caches.
		SourceFileHashes.Empty();
	}

	virtual bool Resolve(const TArray<FString>& InFilesMine, const TArray<FString>& InFilesTheirs, bool bInteractive /* = true */) override
	{
		if (InFilesMine.IsEmpty() && InFilesTheirs.IsEmpty())
		{
			return true;
		}

		// ResolveOperation captures the 'InFilesMine' and 'InFilesTheirs' containers as input.

		auto ResolveOperation =
			[&InFilesMine, &InFilesTheirs](const TArray<FString>& /* InFilenames */) -> bool
		{
			FLoreSourceControlProvider& Provider = FLoreSourceControlModule::Get().GetProvider();

			// Resolve files using 'mine' version.
			ECommandResult::Type ResultResolveMine = ECommandResult::Succeeded;
			if (InFilesMine.Num() > 0)
			{
				ResultResolveMine = Provider.Execute(
					ISourceControlOperation::Create<FResolveMine>(), InFilesMine
				);
			}

			// Resolve files using 'theirs' version.
			ECommandResult::Type ResultResolveTheirs = ECommandResult::Succeeded;
			if (InFilesTheirs.Num() > 0)
			{
				ResultResolveTheirs = Provider.Execute(
					ISourceControlOperation::Create<FResolveTheirs>(), InFilesTheirs
				);
			}

			return (ResultResolveMine == ECommandResult::Succeeded) && (ResultResolveTheirs == ECommandResult::Succeeded);
		};

		TArray<FString> Files;
		Files.Append(InFilesMine);
		Files.Append(InFilesTheirs);

		// Do any packages need to be saved?

		TArray<UPackage*> PackagesToSave;
		PackagesToSave.Reserve(Files.Num());

		for (const FString& File : Files)
		{
			FString PackageName;
			if (FPackageName::TryConvertFilenameToLongPackageName(File, PackageName))
			{
				UPackage* Package = FindPackage(NULL, *PackageName);
				if (Package != nullptr && Package->IsDirty())
				{
					PackagesToSave.Add(Package);
				}
			}
		}

		if (PackagesToSave.Num() > 0)
		{
			FEditorFileUtils::SaveDirtyPackages(/*bPromptUserToSave=*/false, /*bSaveMapPackages=*/true, /*bSaveContentPackages=*/true);
		}

		// Check if the user is discarding changes.
		// This happens if the user made local modifications to either the Mine or Theirs version and then switches to the other one.

		bool bDiscardingChanges = false;

		// Check if a disk change is necessary.
		//
		// A disk change is necessary if:
		//  ResolveState changes from None to Theirs.
		//  ResolveState changes from Mine to Theirs.
		//  ResolveState changes from Theirs to Mine.
		//
		// A disk change is NOT necessary if:
		//  ResolveState changes from None to Mine.
		//  ResolveState changes from Mine to Mine.
		//  ResolveState changes from Theirs to Theirs.
		//
		// All conflicts start out in ResolveState None, but it'll be the Mine
		// version that's loaded in the world in that state.

		TArray<FString> DiskChanges;
		DiskChanges.Reserve(InFilesMine.Num() + InFilesTheirs.Num());

		for (const FString& File : InFilesMine) // Check files going to Mine.
		{
			if (TSharedPtr<FLoreSourceControlConflictData>* DataPtr = Conflicts.Find(File))
			{
				TSharedPtr<FLoreSourceControlConflictData>& Data = *DataPtr;

				EConflictResolveState OldState = Data->ResolveState;
				if (OldState == EConflictResolveState::Theirs)
				{
					DiskChanges.Add(Data->FileName);

					FString SourceFile = LoreSourceControlUtils::GetConflictFilePathTheirs(Data->FileName);
					bDiscardingChanges |= IsFileChanged(Data->FileName, SourceFile);
				}
			}
		}

		for (const FString& File : InFilesTheirs) // Check files going to Theirs.
		{
			if (TSharedPtr<FLoreSourceControlConflictData>* DataPtr = Conflicts.Find(File))
			{
				TSharedPtr<FLoreSourceControlConflictData>& Data = *DataPtr;

				EConflictResolveState OldState = Data->ResolveState;
				if (OldState == EConflictResolveState::None)
				{
					DiskChanges.Add(Data->FileName);

					FString SourceFile = LoreSourceControlUtils::GetConflictFilePathMine(Data->FileName);
					bDiscardingChanges |= IsFileChanged(Data->FileName, SourceFile);
				}
				if (OldState == EConflictResolveState::Mine)
				{
					DiskChanges.Add(Data->FileName);

					FString SourceFile = LoreSourceControlUtils::GetConflictFilePathMine(Data->FileName);
					bDiscardingChanges |= IsFileChanged(Data->FileName, SourceFile);
				}
			}
		}

		// Prompt if user is about to lose local changes.

		if (bDiscardingChanges && bInteractive)
		{
			if (!ShowDiscardModal())
			{
				return false;
			}
		}

		// Pass in the 'DiskChanges' container instead of the 'Files' container.
		// Otherwise, if an asset goes from 'ResolveState.None' to 'ResolveState.Mine' it will unnecessarily trigger a world reload.

		return SourceControlHelpers::ApplyOperationAndReloadPackages(DiskChanges, ResolveOperation, /*bReloadWorld=*/true, /*bInteractive=*/false);
	}

	virtual bool Diff(const FString& File) override
	{
		if (TSharedPtr<FLoreSourceControlConflictData>* ConflictData = Conflicts.Find(File))
		{
			const FLoreSourceControlConflictData::FRevision& MineData = (*ConflictData)->Mine;
			const FLoreSourceControlConflictData::FRevision& TheirsData = (*ConflictData)->Theirs;

			UObject* AssetMine = GetAssetObjectMine(File, MineData.RevisionId);
			UObject* AssetTheirs = GetAssetObjectTheirs(File, TheirsData.RevisionId);

			if (AssetMine != nullptr && AssetTheirs != nullptr)
			{
				FRevisionInfo RevisionInfoMine;
				RevisionInfoMine.Revision = MineData.RevisionId;
				RevisionInfoMine.Changelist = StaticCast<int32>(MineData.RevisionSequence);
				RevisionInfoMine.Date = MineData.DateModified;

				FRevisionInfo RevisionInfoTheirs;
				RevisionInfoTheirs.Revision = TheirsData.RevisionId;
				RevisionInfoTheirs.Changelist = StaticCast<int32>(TheirsData.RevisionSequence);
				RevisionInfoTheirs.Date = TheirsData.DateModified;

				IAssetTools& ToolsModule = FModuleManager::LoadModuleChecked<FAssetToolsModule>("AssetTools").Get();
				ToolsModule.Get().DiffAssets(AssetMine, AssetTheirs, RevisionInfoMine, RevisionInfoTheirs);

				return true;
			}
		}

		return false;
	}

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

	virtual bool FocusVisualStudioCode(const FString& File) override
	{
		return MergeVisualStudioCode(File);
	}

	virtual bool MergeVisualStudioCode(const FString& File) override
	{
		FLoreSourceControlProvider& Provider = FLoreSourceControlModule::Get().GetProvider();

		// Does not actually resolve the file just yet, but presents the user with a
		// three way merge view through which the file can be resolved. Any changes that
		// are written to disk are picked up by Lore's file system watcher.

		const FString BasePath = LoreSourceControlUtils::GetConflictFilePathBase(File);
		const FString MinePath = LoreSourceControlUtils::GetConflictFilePathMine(File);
		const FString TheirsPath = LoreSourceControlUtils::GetConflictFilePathTheirs(File);

		if (FLoreSourceControlModule::Get().OnMergeFile().IsBound())
		{
			return FLoreSourceControlModule::Get().OnMergeFile().Execute(
				File, BasePath, MinePath, TheirsPath
			);
		}
		else
		{
			return false;
		}
	}

	virtual bool ShowConfirmModal() override
	{
		if (LoreSourceControlUtils::CanPromptUser())
		{
			const FString ConflictingBranchName = Conflicts.Num() > 0 ? Conflicts.FindArbitraryElement()->Value->Theirs.RevisionBranchName : FString();

			const FText Branch = FText::FromString(ConflictingBranchName);
			const FText Title = LOCTEXT("Confirm_Title", "Resolve Conflicts");
			const FText Message = LOCTEXT("Confirm_Message",
				"For conflicts resolved with \"Current\": your local conflicting changes will be favored over those from latest revision on '{0}'.\n"
				"For conflicts resolved with \"Incoming\": your local conflicting changes will be overwritten by those from latest revision on '{0}'.");
			const FText ActionConfirm = LOCTEXT("Confirm_Confirm", "Resolve Conflicts");
			const FText ActionCancel = LOCTEXT("Confirm_Cancel", "Cancel");

			FSuppressableWarningDialog::FSetupInfo Info(FText::Format(Message, { Branch }), Title, "ConflictResolution_Confirm_Warning");
			Info.ConfirmText = ActionConfirm;
			Info.CancelText = ActionCancel;
			Info.Image = const_cast<FSlateBrush*>(FAppStyle::GetBrush(TEXT("Icons.Info")));

			FSuppressableWarningDialog ResolveConflicts(Info);
			return (ResolveConflicts.ShowModal() != FSuppressableWarningDialog::Cancel);
		}
		else
		{
			return true;
		}
	}

	bool ShowLoadLevelModal()
	{
		if (LoreSourceControlUtils::CanPromptUser())
		{
			const FText Title = LOCTEXT("LoadLevel_Title", "Loading Level");
			const FText Message = LOCTEXT("LoadLevel_Message",
				"This conflict is in a different level. Would you like to load that level in order to preview it?");
			const FText ActionConfirm = LOCTEXT("LoadLevel_Confirm", "Yes");
			const FText ActionCancel = LOCTEXT("LoadLevel_Cancel", "No");

			FSuppressableWarningDialog::FSetupInfo Info(Message, Title, "ConflictResolution_LoadLevel_Warning");
			Info.ConfirmText = ActionConfirm;
			Info.CancelText = ActionCancel;
			Info.Image = const_cast<FSlateBrush*>(FAppStyle::GetBrush(TEXT("Icons.WarningWithColor")));

			FSuppressableWarningDialog ResolveConflicts(Info);
			return (ResolveConflicts.ShowModal() != FSuppressableWarningDialog::Cancel);
		}
		else
		{
			return true;
		}
	}

	bool ShowDiscardModal()
	{
		if (LoreSourceControlUtils::CanPromptUser())
		{
			const FText Title = LOCTEXT("Discard_Title", "Discard latest changes");
			const FText Message = LOCTEXT("Discard_Message",
				"Switching your selection will discard the local changes you've made on top of your previous selection. "
				"Are you sure you wish to proceed?");
			const FText ActionConfirm = LOCTEXT("Discard_Confirm", "Discard Changes");
			const FText ActionCancel = LOCTEXT("Discard_Cancel", "Cancel");

			FSuppressableWarningDialog::FSetupInfo Info(Message, Title, "ConflictResolution_Discard_Warning");
			Info.ConfirmText = ActionConfirm;
			Info.CancelText = ActionCancel;
			Info.Image = const_cast<FSlateBrush*>(FAppStyle::GetBrush(TEXT("Icons.WarningWithColor")));

			FSuppressableWarningDialog DiscardChanges(Info);
			return (DiscardChanges.ShowModal() != FSuppressableWarningDialog::Cancel);
		}
		else
		{
			return true;
		}
	}

	virtual bool IsDiffable(const FString& File) override
	{
		return FPackageName::IsPackageFilename(File) && FModuleManager::Get().IsModuleLoaded("AssetTools");
	}

	virtual bool IsFocusableInViewport(const FString& File) override
	{
		return FLoreSourceControlModule::Get().GetFocus().IsFocusableInViewport(File);
	}

	virtual bool IsFocusableInContentBrowser(const FString& File) override
	{
		return FLoreSourceControlModule::Get().GetFocus().IsFocusableInContentBrowser(File);
	}

	virtual bool IsFocusableInReferenceViewer(const FString& File) override
	{
		return FLoreSourceControlModule::Get().GetFocus().IsFocusableInReferenceViewer(File);
	}

	virtual int32 GetNumConflictsUpcoming() override
	{
		return FLoreSourceControlModule::Get().GetProvider().GetNumConflictsUpcoming();
	}

	bool IsFileChanged(const FString& File, const FString& SourceFile)
	{
		FMD5Hash FileHash = FMD5Hash::HashFile(*File);

		FMD5Hash SourceFileHash;
		if (FMD5Hash* SourceFileHashPtr = SourceFileHashes.Find(SourceFile))
		{
			SourceFileHash = *SourceFileHashPtr;
		}
		else
		{
			SourceFileHash = FMD5Hash::HashFile(*SourceFile);
			SourceFileHashes.Add(SourceFile, SourceFileHash);
		}

		return FileHash != SourceFileHash;
	}

public:
	virtual FDelegateHandle RegisterSourceControlConflictsChanged(const FLoreSourceControlConflictsChanged::FDelegate& SourceControlConflictsChanged) override
	{
		return OnSourceControlConflictsChanged.Add(SourceControlConflictsChanged);
	}

	virtual void UnregisterSourceControlConflictsChanged(FDelegateHandle Handle)
	{
		OnSourceControlConflictsChanged.Remove(Handle);
	}

private:
	/** Populates the FLoreSourceControlConflictData::FRevision fields */
	void GatherRevisionData(TSharedPtr<FLoreSourceControlConflictData>& OutData)
	{
		const FString& Filename = OutData->FileName;

		const FString ConflictFilePathMine = LoreSourceControlUtils::GetConflictFilePathMine(Filename);
		const FString ConflictMetadataPathMine = LoreSourceControlUtils::GetConflictMetadataPathMine(Filename);
		const FString ConflictThumbnailPathMine = LoreSourceControlUtils::GetConflictThumbnailPathMine(Filename);
		GatherRevisionData(OutData->Mine, ConflictMetadataPathMine, ConflictThumbnailPathMine);

		const FString ConflictMetadataPathTheirs = LoreSourceControlUtils::GetConflictMetadataPathTheirs(Filename);
		const FString ConflictThumbnailPathTheirs = LoreSourceControlUtils::GetConflictThumbnailPathTheirs(Filename);
		GatherRevisionData(OutData->Theirs, ConflictMetadataPathTheirs, ConflictThumbnailPathTheirs);
		
		// Hardcode the 'mine' version to current user to indicate it's the local set of changes.
		OutData->Mine.UserId = FLoreSourceControlModule::Get().GetClientInfo().GetUserId();
		OutData->Mine.UserName = FLoreSourceControlModule::Get().GetClientInfo().GetUserName();
	}

	/** Populates the FLoreSourceControlConflictData::ResolveState field */
	void GatherStateData(TSharedPtr<FLoreSourceControlConflictData>& OutData, const FLoreSourceControlStateRef& InState)
	{
		switch (InState->ResolveState)
		{
		case ELoreResolveState::None:
			OutData->ResolveState = EConflictResolveState::None;
			break;
		case ELoreResolveState::Mine:
			OutData->ResolveState = EConflictResolveState::Mine;
			break;
		case ELoreResolveState::Theirs:
			OutData->ResolveState = EConflictResolveState::Theirs;
			break;
		case ELoreResolveState::Base:
			OutData->ResolveState = EConflictResolveState::Base;
			break;
		case ELoreResolveState::Merge:
			OutData->ResolveState = EConflictResolveState::Merge;
			break;
		case ELoreResolveState::AutoMerge:
			OutData->ResolveState = EConflictResolveState::AutoMerge;
			break;
		}
	}

	/** Populates the FLoreSourceControlConflictData::bMergeable field */
	void GatherMergeableData(TSharedPtr<FLoreSourceControlConflictData>& OutData, const FLoreSourceControlStateRef& InState)
	{
		if (InState->bMergeable)
		{
			const FString& Filename = OutData->FileName;

			const FString ConflictFilePathBase = LoreSourceControlUtils::GetConflictFilePathBase(Filename);
			const FString ConflictFilePathMine = LoreSourceControlUtils::GetConflictFilePathMine(Filename);
			const FString ConflictFilePathTheirs = LoreSourceControlUtils::GetConflictFilePathTheirs(Filename);

			IPlatformFile& PlatformFile = FPlatformFileManager::Get().GetPlatformFile();
			bool bBaseExists = PlatformFile.FileExists(*ConflictFilePathBase);
			bool bMineExists = PlatformFile.FileExists(*ConflictFilePathMine);
			bool bTheirsExists = PlatformFile.FileExists(*ConflictFilePathTheirs);

			OutData->bMergeable = bBaseExists && bMineExists && bTheirsExists;
		}
		else
		{
			OutData->bMergeable = false;
		}
	}

	/** Populates either the Mine or Theirs revision fields */
	bool GatherRevisionData(FLoreSourceControlConflictData::FRevision& OutData, const FString& InPathMetadata, const FString& InPathThumbnail)
	{
		IPlatformFile& PlatformFile = FPlatformFileManager::Get().GetPlatformFile();

		bool bThumbnailExists = PlatformFile.FileExists(*InPathThumbnail);
		if (bThumbnailExists)
		{
			OutData.ThumbFileName = InPathThumbnail;
		}

		bool bMetadataExists = PlatformFile.FileExists(*InPathMetadata);
		if (bMetadataExists)
		{
			// Not using streaming Json here, but the files are very small so should not be noticeable.

			FString JsonText;

			if (!FFileHelper::LoadFileToString(JsonText, *InPathMetadata))
			{
				UE_LOGF(LogLoreConflictResolution, Warning, "Could not read metadata file: %ls.", *InPathMetadata);
				return false;
			}

			FLoreSourceControlMetadata Metadata;
			if (!Metadata.FromJson(JsonText))
			{
				UE_LOGF(LogLoreConflictResolution, Warning, "Could not parse metadata file: %ls.", *InPathMetadata);
				return false;
			}

			OutData.UserName = Metadata.Extended.User.DisplayName;
			OutData.UserId = Metadata.Extended.User.Id;
			OutData.AssetName = Metadata.AssetName;
			OutData.AssetClass = Metadata.AssetClass;
			OutData.AssetColor = (Metadata.AssetColor.IsEmpty())
				? FColor::Transparent
				: FColor::FromHex(Metadata.AssetColor);
			OutData.RevisionId = Metadata.Extended.SnapshotId;
			OutData.RevisionSequence = Metadata.Extended.SnapshotSequence;
			OutData.RevisionDescription = Metadata.Extended.SnapshotDescription;
			OutData.RevisionBranchId = Metadata.Extended.BranchId;
			OutData.RevisionBranchName = Metadata.Extended.BranchName;
			OutData.DateModified = Metadata.Extended.CreatedAt;
			OutData.Size = Metadata.Extended.FileSize;
			OutData.bDeleted = Metadata.Extended.bDeleted;

			OutData.Tags.Reserve(Metadata.Tags.Num());
			for (const FLoreSourceControlMetadata::FTag& Tag : Metadata.Tags)
			{
				OutData.Tags.Add(Tag.Name, Tag.Value);
			}
		}
		
		return true;
	}

private:
	/** For notifying when the conflict data is changed */
	FLoreSourceControlConflictsChanged OnSourceControlConflictsChanged;

	/** For receiving notifications about changed source control states */
	FDelegateHandle SourceControlStateChangedDelegateHandle;

	/** Conflicts */
	TMap<FString, TSharedPtr<FLoreSourceControlConflictData>> Conflicts;

	/** The /conflicts source file and its cached hash */
	TMap<FString, FMD5Hash> SourceFileHashes;

	/** The Tick handle */
	FTSTicker::FDelegateHandle TickHandle;

	/** The current project directory */
	FString ProjectDirectory;

	/** Flags */
	bool bInitialized = false;
};

namespace LoreSourceControlConflictResolution
{

TSharedRef<ILoreSourceControlConflictResolutionController> Get()
{
	static TSharedPtr<ILoreSourceControlConflictResolutionController> Controller = MakeShared<FLoreSourceControlConflictResolutionController>();
	return Controller.ToSharedRef();
}

}

#undef LOCTEXT_NAMESPACE