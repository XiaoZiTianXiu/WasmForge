// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "LoreSourceControlBranchExplorerController.h"
#include "LoreSourceControlPrivateOperations.h"
#include "LoreSourceControlBranchHistoryController.h"
#include "LoreSourceControlModule.h"
#include "LoreSourceControlNotification.h"
#include "ISourceControlModule.h"
#include "ISourceControlProvider.h"
#include "ILoreSourceControlSlateModule.h"
#include "Editor.h"
#include "StatusBarSubsystem.h"
#include "SourceControlWindows.h"
#include "LoreSourceControlHandlers.h"
#include "LoreSourceControlCached.h"
#include "LoreSourceControlPersonalBranch.h"
#include "UnsavedAssetsTrackerModule.h"
#include "LoreSourceControlCVars.h"
#include "LoreSourceControlAPI.h"
#include "LoreSourceControlUtils.h"
#include "LoreSourceControlBranchExplorerHistoryController.h"
#include "LoreSourceControlBranchExplorerRevisionDetailsController.h"
#include "Internationalization/Culture.h"
#include "Misc/MessageDialog.h"
#include "LoreBranchExplorerUserSettings.h"
#include "Framework/Application/SlateApplication.h"
#include "Framework/Notifications/NotificationManager.h"
#include "Widgets/Notifications/SNotificationList.h"
#include "Styling/AppStyle.h"

DEFINE_LOG_CATEGORY_STATIC(LogLoreBranchExplorer, Log, All);

#define LOCTEXT_NAMESPACE "LoreSourceControlBranchExplorerController"

namespace
{

static FLoreBranchExplorerBranchData BranchDataFromRef(const FLoreSourceControlBranch& InBranch)
{
	FLoreBranchExplorerBranchData BranchData;
	BranchData.Id                    = InBranch.Id;
	BranchData.Name                  = InBranch.Name;
	BranchData.Category              = InBranch.Category;
	BranchData.ParentId              = InBranch.Parent;
	BranchData.HeadLocal             = InBranch.HeadLocal;
	BranchData.HeadRemote            = InBranch.HeadRemote;
	BranchData.BranchPoint           = InBranch.BranchPoint;
	BranchData.CreatedBy.Id          = InBranch.CreatedById;
	BranchData.CreatedBy.DisplayName = InBranch.CreatedBy;
	BranchData.CreatedAt             = InBranch.CreatedAt;
	BranchData.bDeletedLocal         = InBranch.bDeletedLocal;
	BranchData.bDeletedRemote        = InBranch.bDeletedRemote;
	BranchData.Stack.Reserve(InBranch.Stack.Num());
	for (const FLoreSourceControlBranchPoint& BranchPoint : InBranch.Stack)
	{
		BranchData.Stack.Emplace(BranchPoint.Branch);
	}
	return BranchData;
}

static FLoreBranchExplorerBranchData BranchDataFromInfo(const FString& InRepositoryRoot, const TMap<FString, FString>& InBranchInfo)
{
	FLoreBranchExplorerBranchData BranchData;
	BranchData.Id                    = InBranchInfo.FindRef(ELoreBranchInfoKeys::Id);
	BranchData.Name                  = InBranchInfo.FindRef(ELoreBranchInfoKeys::Name);
	BranchData.Category              = InBranchInfo.FindRef(ELoreBranchInfoKeys::Category);
	BranchData.ParentId              = InBranchInfo.FindRef(ELoreBranchInfoKeys::Parent);
	BranchData.HeadLocal             = InBranchInfo.FindRef(ELoreBranchInfoKeys::HeadLocal);
	BranchData.HeadRemote            = InBranchInfo.FindRef(ELoreBranchInfoKeys::HeadRemote);
	BranchData.BranchPoint           = InBranchInfo.FindRef(ELoreBranchInfoKeys::BranchPoint);
	BranchData.CreatedBy.Id          = InBranchInfo.FindRef(ELoreBranchInfoKeys::CreatedById);
	BranchData.CreatedBy.DisplayName = InBranchInfo.FindRef(ELoreBranchInfoKeys::CreatedBy);
	FDateTime::ParseIso8601(*InBranchInfo.FindRef(ELoreBranchInfoKeys::CreatedAt), BranchData.CreatedAt);
	BranchData.bDeletedLocal         = InBranchInfo.FindRef(ELoreBranchInfoKeys::DeletedLocal).ToBool();
	BranchData.bDeletedRemote        = InBranchInfo.FindRef(ELoreBranchInfoKeys::DeletedRemote).ToBool();

	// The branch info leaves out the branch point stack; the ancestors' parents are cached.
	FString AncestorId = BranchData.ParentId;
	while (!AncestorId.IsEmpty() && !BranchData.Stack.Contains(AncestorId))
	{
		BranchData.Stack.Add(AncestorId);
		AncestorId = LoreSourceControlCached::GetBranchParentId(InRepositoryRoot, AncestorId);
	}
	return BranchData;
}

class FArchivedBranchToastNotifier
{
public:
	~FArchivedBranchToastNotifier()
	{
		Hide();
	}

	void Evaluate(const TSharedPtr<FLoreBranchExplorerBranchData>& BranchData)
	{
		check(IsInGameThread());

		const bool bArchived = BranchData.IsValid() && BranchData->bDeletedRemote;
		const FString BranchId = bArchived ? BranchData->Id : FString();

		// Branch identity changed (or became empty / non-archived): retire any stale toast and re-arm.
		if (BranchId != NotifiedBranchId)
		{
			Hide();
			NotifiedBranchId = BranchId;
			bDismissed = false;
		}

		// Show only when the branch is archived, the user hasn't dismissed it, and no toast is up yet.
		if (bArchived && !bDismissed && !Notification.IsValid())
		{
			Show(*BranchData);
		}
	}

private:
	void Show(const FLoreBranchExplorerBranchData& BranchData)
	{
		check(IsInGameThread());

		const FText Message = FText::Format(
			LOCTEXT("ArchivedBranchToast_Message", "The current branch '{0}' has been archived on the server. Checking in new changes will restore it."),
			FText::FromString(BranchData.Name)
		);

		FNotificationInfo Info(Message);
		Info.bFireAndForget = false;
		Info.bUseThrobber = false;
		Info.ExpireDuration = 0.0f;
		Info.FadeOutDuration = 0.0f;
		Info.Image = FAppStyle::GetBrush("Icons.WarningWithColor");
		Info.ButtonDetails.Add(FNotificationButtonInfo(
			LOCTEXT("ArchivedBranchToast_Dismiss", "Dismiss"),
			LOCTEXT("ArchivedBranchToast_Dismiss_Tooltip", "Dismiss this notification"),
			FSimpleDelegate::CreateLambda([this]()
			{
				bDismissed = true;
				Hide();
			})));

		Notification = FSlateNotificationManager::Get().AddNotification(Info);

		if (TSharedPtr<SNotificationItem> Pin = Notification.Pin())
		{
			Pin->SetCompletionState(SNotificationItem::CS_Pending);
		}
	}

	void Hide()
	{
		if (TSharedPtr<SNotificationItem> Pin = Notification.Pin())
		{
			Pin->SetCompletionState(SNotificationItem::CS_None);
			Pin->ExpireAndFadeout();
		}
		Notification.Reset();
	}

	TWeakPtr<SNotificationItem> Notification;
	FString NotifiedBranchId;
	bool bDismissed = false;
};

}

class FLoreSourceControlBranchExplorerController : public ILoreSourceControlBranchExplorerController
{
public:
	FLoreSourceControlBranchExplorerController()
		: HistoryController(MakeShared<FLoreSourceControlBranchExplorerHistoryController>(*this, Cache))
		, RevisionDetailsController(MakeShared<FLoreSourceControlBranchExplorerRevisionDetailsController>(Cache))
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

	virtual ~FLoreSourceControlBranchExplorerController()
	{
		UnregisterProjectsHandlers();
		UnregisterBranchHandlers();
		UnregisterCultureHandler();

		FTSTicker::RemoveTicker(TickHandle);
		TickHandle.Reset();
	}

private:
	void RegisterProjectHandlers()
	{
		if (ISourceControlModule* SourceControlModule = ISourceControlModule::GetPtr())
		{
			if (!ProjectsChangedHandle.IsValid())
			{
				ProjectsChangedHandle = SourceControlModule->OnCustomProjectsChanged().AddSP(
					this, &FLoreSourceControlBranchExplorerController::OnProjectsChangedHandler
				);
			}
		}
	}

	void UnregisterProjectsHandlers()
	{
		if (ISourceControlModule* SourceControlModule = ISourceControlModule::GetPtr())
		{
			if (ProjectsChangedHandle.IsValid())
			{
				SourceControlModule->OnCustomProjectsChanged().Remove(ProjectsChangedHandle);
			}

			ProjectsChangedHandle.Reset();
		}
	}

	void RegisterBranchHandlers()
	{
		if (FLoreSourceControlModule* LoreModule = FLoreSourceControlModule::TryGet())
		{
			FLoreSourceControlNotification& Notification = LoreModule->GetNotification();
			if (!BranchCreatedHandle.IsValid())
			{
				BranchCreatedHandle = Notification.OnBranchCreated().AddSP(
					this, &FLoreSourceControlBranchExplorerController::OnBranchCreatedHandler
				);
			}
			if (!BranchDeletedHandle.IsValid())
			{
				BranchDeletedHandle = Notification.OnBranchDeleted().AddSP(
					this, &FLoreSourceControlBranchExplorerController::OnBranchDeletedHandler
				);
			}
			if (!BranchPushedHandle.IsValid())
			{
				BranchPushedHandle = Notification.OnBranchPushed().AddSP(
					this, &FLoreSourceControlBranchExplorerController::OnBranchPushedHandler
				);
			}
		}
	}

	void UnregisterBranchHandlers()
	{
		if (FLoreSourceControlModule* LoreModule = FLoreSourceControlModule::TryGet())
		{
			FLoreSourceControlNotification& Notification = LoreModule->GetNotification();
			if (BranchPushedHandle.IsValid())
			{
				Notification.OnBranchPushed().Remove(BranchPushedHandle);
			}
			if (BranchDeletedHandle.IsValid())
			{
				Notification.OnBranchDeleted().Remove(BranchDeletedHandle);
			}
			if (BranchCreatedHandle.IsValid())
			{
				Notification.OnBranchCreated().Remove(BranchCreatedHandle);
			}

			BranchPushedHandle.Reset();
			BranchDeletedHandle.Reset();
			BranchCreatedHandle.Reset();
		}
	}

	void RegisterCultureHandler()
	{
		if (!OnCultureChangedHandle.IsValid() && FInternationalization::IsAvailable())
		{
			OnCultureChangedHandle = FInternationalization::Get().OnCultureChanged().AddSP(
				this, &FLoreSourceControlBranchExplorerController::OnCultureChangedHandler);
		}
	}

	void UnregisterCultureHandler()
	{
		if (OnCultureChangedHandle.IsValid())
		{
			if (FInternationalization::IsAvailable())
			{
				FInternationalization::Get().OnCultureChanged().Remove(OnCultureChangedHandle);
			}
			OnCultureChangedHandle.Reset();
		}
	}

	void OnProjectsChangedHandler()
	{
	}

	void OnBranchCreatedHandler(const FString& InRepositoryRoot, const FLoreEventBranchCreatedData& InEventData)
	{
		check(IsInGameThread());

		// Request created branch info to update the cache, instead of requesting a whole BranchList operation.
		// The operation's Refresh call will broadcast the branch events
		TSharedRef<FBranchInfo> Operation = ISourceControlOperation::Create<FBranchInfo>();
		Operation->SetBranch(InEventData.Branch);
		
		FLoreSourceControlModule::Get().GetProvider().Execute(Operation, TArray<FString>{ InRepositoryRoot }, EConcurrency::Asynchronous);
	}

	void OnBranchDeletedHandler(const FString& InRepositoryRoot, const FLoreEventBranchDeletedData& InEventData)
	{
		check(IsInGameThread());

		// Request deleted branch info to update the cache, instead of requesting a whole BranchList operation.
		// The operation's Refresh call will broadcast the branch events
		TSharedRef<FBranchInfo> Operation = ISourceControlOperation::Create<FBranchInfo>();
		Operation->SetBranch(InEventData.Branch);

		FLoreSourceControlModule::Get().GetProvider().Execute(Operation, TArray<FString>{ InRepositoryRoot }, EConcurrency::Asynchronous);
	}

	void OnBranchPushedHandler(const FString& InRepositoryRoot, const FLoreEventBranchPushedData& InEventData)
	{
		check(IsInGameThread());

		// Request pushed branch info to update the cache, instead of requesting a whole BranchList operation.
		TSharedRef<FBranchInfo> Operation = ISourceControlOperation::Create<FBranchInfo>();
		Operation->SetBranch(InEventData.Branch);

		FLoreSourceControlModule::Get().GetProvider().Execute(Operation, TArray<FString>{ InRepositoryRoot }, EConcurrency::Asynchronous,
			FSourceControlOperationComplete::CreateSPLambda(this,
				[this, InRepositoryRoot = InRepositoryRoot, Revision = InEventData.Revision, UserId = InEventData.UserId](const FSourceControlOperationRef& InOperation, ECommandResult::Type InResult)
				{
					if (InResult != ECommandResult::Succeeded)
					{
						return;
					}
					if (InRepositoryRoot != CurrentRepositoryRoot)
					{
						return;
					}

					TSharedRef<FBranchInfo, ESPMode::ThreadSafe> Operation = StaticCastSharedRef<FBranchInfo>(InOperation);

					const TMap<FString, FString>& BranchInfo = Operation->GetBranchInfo();
					if (BranchInfo.IsEmpty())
					{
						return;
					}

					// A delayed push can land after its branch was archived, and would otherwise announce
					// a branch the graph has already been told to remove.
					const bool bDeletedRemote = BranchInfo.FindRef(ELoreBranchInfoKeys::DeletedRemote).ToBool();
					if (bDeletedRemote)
					{
						return;
					}

					// Now that the cache is updated broadcast onwards.
					OnSourceControlBranchPushed.Broadcast(InRepositoryRoot, Operation->GetBranch(), Revision, UserId);
				}
			)
		);
	}

	void OnCultureChangedHandler()
	{
		OnSourceControlCultureChanged.Broadcast(
			FInternationalization::Get().GetCurrentLanguage()->GetName(),
			FInternationalization::Get().GetCurrentLocale()->GetName());
	}

public:
	void Tick()
	{
		if (!FLoreSourceControlModule::Get().GetProvider().IsAvailable())
		{
			if (bIsAvailableLore)
			{
				bIsRewound = false;
				bIsAvailableLore = false;
				OnSourceControlUnavailable.Broadcast();

				// Reset.
				RepositoryRoot = FString();

				Branches.Empty();
				PersonalBranchOwners.Empty();
				ArchivedBranches.Empty();
				SelectedBranchId.Empty();

				CurrentRepositoryRoot = FString();
				CurrentBranchId = FString();
				CurrentRevisionId = FString();

				// The repositories may have changed by the time it is back
				Cache.Reset();
				RevisionDetailsController->Reset();
				ResetRevisions();
			}

			// Do nothing if source control is not available yet
			return;
		}
		else
		{
			if (!bIsAvailableLore)
			{
				bIsAvailableLore = true;
				OnSourceControlAvailable.Broadcast();
			}
		}

		const FString SourceControlProjectDir = LoreSourceControlUtils::GetSourceControlProjectDir();
		const FString SourceControlRepositoryRoot = LoreSourceControlUtils::FindRepositoryRoot(SourceControlProjectDir);

		const bool bMainRepositoryChanged = (RepositoryRoot != SourceControlRepositoryRoot);
		if (bMainRepositoryChanged)
		{
			RepositoryRoot = SourceControlRepositoryRoot;
			DoRefresh(RepositoryRoot); // Updates CurrentRepositoryRoot.
		}

		RegisterProjectHandlers();
		RegisterBranchHandlers();
		RegisterCultureHandler();
	}

	virtual bool IsAvailableLore() const override
	{
		return bIsAvailableLore;
	}

	virtual bool IsRepositoryRewound(const FString& InRepositoryRoot) const override
	{
		return FLoreSourceControlModule::Get().GetClientInfo().IsLocalRewound(InRepositoryRoot);
	}

	virtual bool IsRepositoryModified(const FString& InRepositoryRoot) const override
	{
		return LoreSourceControlCached::GetLocalFileChanges(InRepositoryRoot) > 0;
	}

	virtual void TickSourceControl() const override
	{
		ISourceControlModule::Get().Tick();
	}

	virtual void Refresh() override
	{
		DoRefresh(CurrentRepositoryRoot);
	}

	void DoRefresh(const FString& InCurrentRepositoryRoot)
	{
		// Captured before the block below overwrites CurrentRepositoryRoot.
		const bool bModuleChanged = CurrentRepositoryRoot != InCurrentRepositoryRoot;

		// Set new project directory.
		if (bModuleChanged)
		{
			SaveSettingsToDisk(CurrentRepositoryRoot);

			Branches.Empty();
			PersonalBranchOwners.Empty();
			ArchivedBranches.Empty();
			SelectedBranchId.Empty();

			CurrentRepositoryRoot = InCurrentRepositoryRoot;
			CurrentBranchId = GetBranchId(CurrentRepositoryRoot);
			CurrentRevisionId = GetRevisionId(CurrentRepositoryRoot);

			ResetRevisions();

			// Adopted as the new repository's baseline so the check below does not report it as a change.
			bIsRewound = LoreSourceControlCached::GetLocalRewound(CurrentRepositoryRoot);

			LoadSettingsFromDisk(CurrentRepositoryRoot);
		}

		// Deliberately looser than HasBranchCommitted: the branch list renders heads, so it should
		// redraw whenever any of them differ, including on first observation.
		auto DoHeadsDiffer = [](const TMap<FString, FString>& InOldHeads, const TMap<FString, FString>& InNewHeads) -> bool
		{
			if (InOldHeads.Num() != InNewHeads.Num())
			{
				return true;
			}
			for (const TPair<FString, FString>& Entry : InNewHeads)
			{
				const FString* OldHead = InOldHeads.Find(Entry.Key);
				if (OldHead == nullptr || *OldHead != Entry.Value)
				{
					return true;
				}
			}
			return false;
		};

		// Grab old state. Must happen before RebuildBranchList, which overwrites Branches in place.
		const FBranchListSnapshot SnapshotOld = CaptureBranchListSnapshot(CurrentBranchId, CurrentRevisionId);

		// Rebuild state.
		RebuildBranchList();

		// Grab new state.
		const FBranchListSnapshot SnapshotNew = CaptureBranchListSnapshot(CurrentBranchId, CurrentRevisionId);

		// Compare old to new state.
		// Broadcast 'branch create' and 'branch delete' events.
		const TSet<FString> BranchesCreated = SnapshotNew.LiveBranchIds.Difference(SnapshotOld.LiveBranchIds);
		const TSet<FString> BranchesDeleted = SnapshotOld.LiveBranchIds.Difference(SnapshotNew.LiveBranchIds);
		if (SnapshotOld.LiveBranchIds.Num() > 0) // Don't broadcast 'Create' on connect / open.
		{
			for (const FString& BranchId : BranchesCreated)
			{
				OnSourceControlBranchCreated.Broadcast(CurrentRepositoryRoot, BranchId);
			}
		}
		if (SnapshotNew.LiveBranchIds.Num() > 0) // Don't broadcast 'Delete' on disconnect / close.
		{
			for (const FString& BranchId : BranchesDeleted)
			{
				OnSourceControlBranchDeleted.Broadcast(CurrentRepositoryRoot, BranchId);
			}
		}

		// Broadcast 'module changed' event.
		if (bModuleChanged)
		{
			OnSourceControlModuleChanged.Broadcast();
		}
		
		// Broadcast 'branch list changed' event.
		const bool bBranchesOrRevisionsChanged = BranchesCreated.Num() > 0 || BranchesDeleted.Num() > 0
			|| DoHeadsDiffer(SnapshotOld.LocalHeads, SnapshotNew.LocalHeads)
			|| DoHeadsDiffer(SnapshotOld.RemoteHeads, SnapshotNew.RemoteHeads);
		if (bBranchesOrRevisionsChanged)
		{
			OnSourceControlBranchListChanged.Broadcast(CurrentRepositoryRoot);
		}

		// Broadcast 'branch switched' event.
		// This is when editor switches branch rather than through user interaction.
		// This event includes the revision so there is no need to send a follow up 'branch synced' event
		if (SnapshotOld.CurrentBranchId != SnapshotNew.CurrentBranchId)
		{
			SetSelectedBranch(FString());
			OnSourceControlBranchSwitched.Broadcast(CurrentRepositoryRoot, SnapshotNew.CurrentBranchId, SnapshotNew.CurrentRevisionId);
		}
		// Broadcast 'branch synced' event.
		else if (SnapshotOld.CurrentRevisionId != SnapshotNew.CurrentRevisionId)
		{
			OnSourceControlBranchSynced.Broadcast(CurrentRepositoryRoot, SnapshotNew.CurrentRevisionId);
		}

		// Broadcast 'revision committed' event.
		BroadcastCommittedBranches(SnapshotOld, SnapshotNew);

		// The selected branch stays listed while archived, so its history is kept with it
		TSet<FString> BranchesForgotten;
		for (const FString& BranchId : BranchesDeleted)
		{
			if (BranchId != SelectedBranchId)
			{
				Cache.RemoveContext(CurrentRepositoryRoot, BranchId);
				BranchesForgotten.Add(BranchId);
			}
		}
		HistoryController->OnBranchListRefreshed(BranchesForgotten);

		// Check if rewound state changed.
		const bool bNewIsRewound = LoreSourceControlCached::GetLocalRewound(CurrentRepositoryRoot);
		if (bNewIsRewound != bIsRewound)
		{
			bIsRewound = bNewIsRewound;
			OnSourceControlRewoundStateChanged.Broadcast(CurrentRepositoryRoot, bIsRewound);
		}

		// An invalid branch (unknown local branch) retires any stale toast and suppresses new ones.
		ArchivedBranchToast.Evaluate(GetBranchData(GetLocalBranchId(CurrentRepositoryRoot)));
	}

	virtual FString GetUserId() const override
	{
		return LoreSourceControlCached::GetUserId();
	}

	virtual TArray<FString> GetRepositoryRoots() const override
	{
		return LoreSourceControlUtils::GetSourceControlRepositories();
	}

	virtual TArray<TSharedPtr<FLoreBranchExplorerBranchData>> GetBranches() const override 
	{
		TArray<TSharedPtr<FLoreBranchExplorerBranchData>> OutArray;
		Branches.GenerateValueArray(OutArray);
		return OutArray;
	}

	virtual TArray<FString> GetVisibleArchivedBranchIds() const override
	{
		TArray<FString> OutArray;
		ArchivedBranches.GenerateKeyArray(OutArray);
		return OutArray;
	}

	virtual bool IsConsolidatedView() const override
	{
		return false;
	}

	virtual FString GetSelectedBranchId() const override
	{
		return IsConsolidatedView() && !SelectedBranchId.IsEmpty() ? SelectedBranchId : GetLocalBranchId(CurrentRepositoryRoot);
	}

	/** An archived branch is only listed while selected, so it is let go once another one is */
	void SetSelectedBranch(const FString& InBranchId)
	{
		const TSharedPtr<FLoreBranchExplorerBranchData> PreviousBranch = GetBranchData(SelectedBranchId);
		SelectedBranchId = InBranchId;

		if (PreviousBranch.IsValid() && PreviousBranch->bDeletedRemote && PreviousBranch->Id != InBranchId)
		{
			if (!ArchivedBranches.Contains(PreviousBranch->Id))
			{
				Cache.RemoveContext(CurrentRepositoryRoot, PreviousBranch->Id);
			}
			OnSourceControlBranchListChanged.Broadcast(CurrentRepositoryRoot);
		}
	}

	/** Only its info tells an archived branch from a gone one; on success the operation refreshes the list with it */
	void RequestSelectedBranchInfo()
	{
		if (SelectedBranchInfoRequestId == SelectedBranchId)
		{
			return;
		}
		SelectedBranchInfoRequestId = SelectedBranchId;

		TSharedRef<FBranchInfo> Operation = ISourceControlOperation::Create<FBranchInfo>();
		Operation->SetBranch(SelectedBranchId);

		FLoreSourceControlModule::Get().GetProvider().Execute(Operation, TArray<FString>{ CurrentRepositoryRoot }, EConcurrency::Asynchronous,
			FSourceControlOperationComplete::CreateSPLambda(this,
				[this, InRepositoryRoot = CurrentRepositoryRoot, BranchId = SelectedBranchId](const FSourceControlOperationRef& InOperation, ECommandResult::Type InResult)
				{
					if (SelectedBranchInfoRequestId == BranchId)
					{
						SelectedBranchInfoRequestId.Empty();
					}
					if (InResult == ECommandResult::Succeeded || InRepositoryRoot != CurrentRepositoryRoot || BranchId != SelectedBranchId)
					{
						return;
					}

					SetSelectedBranch(FString());
					Refresh();
				}
			)
		);
	}

	virtual TSharedPtr<FLoreBranchExplorerBranchData> GetBranchData(const FString& BranchId) const override
	{
		const TSharedPtr<FLoreBranchExplorerBranchData>* Found = Branches.Find(BranchId);
		if (Found && Found->IsValid())
		{
			return *Found;
		}
		return TSharedPtr<FLoreBranchExplorerBranchData>();
	}

	virtual FString GetLocalRepositoryRoot() const override
	{
		return RepositoryRoot;
	}

	virtual FString GetRepositoryRoot() const override
	{
		return CurrentRepositoryRoot;
	}

	virtual FString GetLocalBranchId(const FString& InRepositoryRoot) const override
	{
		return LoreSourceControlCached::GetLocalBranchId(InRepositoryRoot);
	}

	virtual FString GetBranchId(const FString& InRepositoryRoot) const override
	{
		return LoreSourceControlCached::GetBranchId(InRepositoryRoot);
	}

	virtual FString GetRevisionId(const FString& InRepositoryRoot) const override
	{
		return LoreSourceControlCached::GetCurrentRevisionId(InRepositoryRoot);
	}

	virtual FString GetCurrentLocalRevisionId(const FString& InRepositoryRoot) const override
	{
		return LoreSourceControlCached::GetLocalRevisionId(InRepositoryRoot);
	}

	virtual uint64 GetRevisionNumber(const FString& InRevisionId) const override
	{
		return LoreSourceControlCached::GetRevisionNumber(InRevisionId);
	}

	virtual bool IsRewound() const override
	{
		return bIsRewound;
	}

	virtual int32 GetNumConflictsRemaining() const override
	{
		return FLoreSourceControlModule::Get().GetProvider().GetNumConflictsRemaining();
	}

	virtual bool CanSyncToRevision(const FString& InRevisionId, FText* OutErrorMessage /* = nullptr */) const override
	{
		auto NotValid = [&OutErrorMessage](const FText& InErrorMessage) -> bool
		{
			if (OutErrorMessage != nullptr)
			{
				*OutErrorMessage = InErrorMessage;
			}
			return false;
		};

		// Syncing clears the data the conflict resolution relies on
		if (GetNumConflictsRemaining() > 0)
		{
			return NotValid(LOCTEXT("CanSyncToRevisionConflict", "Can't sync while there is a pending conflict."));
		}

		if (!LoreSourceControlBranchHistoryController::Get()->IsSyncLatestAllowed())
		{
			return NotValid(LOCTEXT("CanSyncToRevisionNotAllowed", "Can't sync while the current editor mode has work in progress."));
		}

		// With a personal branch the sync becomes a merge of already merged history, which changes nothing
		if (LoreSourceControlPersonalBranch::IsActive(CurrentRepositoryRoot) || FUnsavedAssetsTrackerModule::Get().GetUnsavedAssetNum() > 0)
		{
			return NotValid(LOCTEXT("CanSyncToRevisionPendingChanges", "Can't sync while there are pending changes. Check in or revert them first."));
		}

		return true;
	}

	virtual void SyncToRevision(const FString& InRevisionId) override
	{
		FText ErrorMessage;
		if (!CanSyncToRevision(InRevisionId, &ErrorMessage))
		{
			LoreSourceControlHandlers::DisplaySourceControlOperationNotification(ErrorMessage, SNotificationItem::CS_None);
			return;
		}

		const bool bBranchHistoryActive = FLoreSourceControlModule::Get().IsBranchHistoryActive();
		if (FSourceControlWindows::SyncRevision(InRevisionId))
		{
			const bool bConflictResolutionActive = FLoreSourceControlModule::Get().IsConflictResolutionActive();
			if (bBranchHistoryActive && !bConflictResolutionActive)
			{
				FLoreSourceControlModule::Get().RequestBranchHistoryPanelFocus();
			}
		}
	}

	virtual void RestoreAsLatest(const FString& InRevisionId) override
	{
		if (CurrentRepositoryRoot.IsEmpty())
		{
			UE_LOGF(LogLoreBranchExplorer, Warning, "Could not restore revision '%ls' as latest: no repository is selected.", *InRevisionId);
			return;
		}

		if (GetNumConflictsRemaining() > 0)
		{
			LoreSourceControlHandlers::DisplaySourceControlOperationNotification(
				LOCTEXT("RestoreAsLatestConflict", "Can't restore as latest while there is a pending conflict."), SNotificationItem::CS_None);
			return;
		}

		// Promotion always targets the revision the local branch is synced to, so a stale view must not
		// restore anything else. Matching it also proves the revision sits on the local branch. The synced
		// revision itself is not comparable: on a personal branch it lives on the personal timeline.
		if (InRevisionId != LoreSourceControlCached::GetLocalRevisionId(CurrentRepositoryRoot))
		{
			UE_LOGF(LogLoreBranchExplorer, Warning,
				"Could not restore revision '%ls' as latest: it is not the local revision '%ls' is synced to.",
				*InRevisionId, *CurrentRepositoryRoot);
			return;
		}

		if (!FLoreSourceControlModule::Get().GetClientInfo().IsLocalRewound(CurrentRepositoryRoot))
		{
			UE_LOGF(LogLoreBranchExplorer, Warning,
				"Could not restore revision '%ls' as latest: '%ls' is not rewound.",
				*InRevisionId, *CurrentRepositoryRoot);
			return;
		}

		const TSharedRef<ILoreSourceControlBranchHistoryController> BranchHistoryController = LoreSourceControlBranchHistoryController::Get();
		if (!BranchHistoryController->IsRestoreAsLatestAllowed())
		{
			UE_LOGF(LogLoreBranchExplorer, Warning, "Could not restore revision '%ls' as latest: restore is not allowed right now.", *InRevisionId);
			return;
		}

		BranchHistoryController->RestoreAsLatest(CurrentRepositoryRoot);
	}

	virtual FLoreSourceControlAvailable& OnProviderAvailable() override
	{
		return OnSourceControlAvailable;
	}

	virtual FLoreSourceControlUnavailable& OnProviderUnavailable() override
	{
		return OnSourceControlUnavailable;
	}

	virtual FLoreSourceControlModuleChanged& OnModuleChanged() override
	{
		return OnSourceControlModuleChanged;
	}

	virtual FLoreSourceControlBranchListChanged& OnBranchListChanged() override
	{
		return OnSourceControlBranchListChanged;
	}

	virtual FLoreSourceControlBranchHighlighted& OnBranchHighlighted() override
	{
		return OnSourceControlBranchHighlighted;
	}

	virtual FLoreSourceControlBranchSwitched& OnBranchSwitched() override
	{
		return OnSourceControlBranchSwitched;
	}

	virtual FLoreSourceControlBranchSynced& OnBranchSynced() override
	{
		return OnSourceControlBranchSynced;
	}

	virtual FLoreSourceControlBranchCreated& OnBranchCreated() override
	{
		return OnSourceControlBranchCreated;
	}

	virtual FLoreSourceControlBranchDeleted& OnBranchDeleted() override
	{
		return OnSourceControlBranchDeleted;
	}

	virtual FLoreSourceControlBranchCommitted& OnBranchCommitted() override
	{
		return OnSourceControlBranchCommitted;
	}

	virtual FLoreSourceControlBranchPushed& OnBranchPushed() override
	{
		return OnSourceControlBranchPushed;
	}

	virtual FLoreSourceControlCultureChanged& OnCultureChanged() override
	{
		return OnSourceControlCultureChanged;
	}

	virtual FLoreSourceControlRewoundStateChanged& OnRewoundStateChanged() override
	{
		return OnSourceControlRewoundStateChanged;
	}

	virtual void HighlightBranch(TSharedRef<FLoreBranchExplorerBranchData> InHighlightedBranch) override
	{
		if (IsConsolidatedView())
		{
			SetSelectedBranch(InHighlightedBranch->Id);
		}
		OnSourceControlBranchHighlighted.Broadcast(CurrentRepositoryRoot, InHighlightedBranch->Id);
	}

	virtual bool SwitchRepository(const FString& InRepositoryRoot) override
	{
		if (CurrentRepositoryRoot != InRepositoryRoot)
		{
			DoRefresh(InRepositoryRoot);
		}
		return true;
	}

	virtual bool CanSwitchRepository(const FString& InRepositoryRoot) const override
	{
		return true;
	}

	virtual bool SwitchBranch(TSharedRef<FLoreBranchExplorerBranchData> InTargetBranch) override
	{
		if (CurrentRepositoryRoot.IsEmpty())
		{
			return false;
		}

		// Switch by branch id rather than name: archived branches don't resolve by name, but an id
		// always resolves (branches are never truly deleted, they just stop appearing in lists).
		if (!LoreSourceControlHandlers::BackupAndSwitchBranch(CurrentRepositoryRoot, InTargetBranch->Id))
		{
			return false;
		}

		// Broadcast branch switch event
		CurrentBranchId = GetBranchId(CurrentRepositoryRoot);
		CurrentRevisionId = GetRevisionId(CurrentRepositoryRoot);
		OnSourceControlBranchSwitched.Broadcast(CurrentRepositoryRoot, CurrentBranchId, CurrentRevisionId);
		return true;
	}

	virtual bool CanSwitchBranch(const TSharedRef<FLoreBranchExplorerBranchData> InTargetBranch, FText* OutErrorMessage /* = nullptr */) const override
	{
		if (CurrentRepositoryRoot.IsEmpty())
		{
			return false;
		}

		return LoreSourceControlHandlers::CanSwitchBranch(CurrentRepositoryRoot, InTargetBranch->Id, InTargetBranch->IsPersonal(), OutErrorMessage);
	}

	virtual void Invoke(const FString& InCorrelationId, const FString& InMethod, const FString& InArgs, const FOnEvent& InCallback) override
	{
		if (InMethod.StartsWith(TEXT("lore_")))
		{
			auto Operation = ISourceControlOperation::Create<FLoreInvoke>();
			Operation->SetCorrelationId(InCorrelationId);
			Operation->SetMethod(InMethod);
			Operation->SetArgs(InArgs);
			Operation->SetHandler(InCallback);

			ISourceControlModule::Get().GetProvider().Execute(Operation, TArray<FString>{ CurrentRepositoryRoot }, EConcurrency::Asynchronous);
		}
		else if (InMethod == TEXT("editorRevisionSync"))
		{
			const TSharedRef<TJsonReader<>> JsonReader = TJsonReaderFactory<>::Create(InArgs);

			TSharedPtr<FJsonObject> JsonObject;
			if (!FJsonSerializer::Deserialize(JsonReader, JsonObject))
			{
				UE_LOGF(LogLoreBranchExplorer, Warning, "Could not handle CEF invoke 'editorRevisionSync': could not parse arguments.");
				return;
			}

			const FString RevisionId = JsonObject->HasField(TEXT("revisionId")) ? JsonObject->GetStringField(TEXT("revisionId")) : FString();
			if (RevisionId.IsEmpty())
			{
				UE_LOGF(LogLoreBranchExplorer, Warning, "Could not handle CEF invoke 'editorRevisionSync': invalid arguments.");
				return;
			}

			SyncToRevision(RevisionId);
		}
		else if (InMethod == TEXT("editorRestoreAsLatest"))
		{
			const TSharedRef<TJsonReader<>> JsonReader = TJsonReaderFactory<>::Create(InArgs);

			TSharedPtr<FJsonObject> JsonObject;
			if (!FJsonSerializer::Deserialize(JsonReader, JsonObject))
			{
				UE_LOGF(LogLoreBranchExplorer, Warning,
					"Could not handle CEF invoke 'editorRestoreAsLatest': could not parse arguments. Args: %ls",
					*InArgs);
				return;
			}

			FString RevisionId;
			if (!JsonObject->TryGetStringField(TEXT("revisionId"), RevisionId) || RevisionId.IsEmpty())
			{
				UE_LOGF(LogLoreBranchExplorer, Warning,
					"Could not handle CEF invoke 'editorRestoreAsLatest': missing required argument 'revisionId'. Args: %ls",
					*InArgs);
				return;
			}

			RestoreAsLatest(RevisionId);
		}
		else if (InMethod == TEXT("editorSetArchivedBranchVisibility"))
		{
			const TSharedRef<TJsonReader<>> JsonReader = TJsonReaderFactory<>::Create(InArgs);
			TSharedPtr<FJsonObject> JsonObject;
			if (!FJsonSerializer::Deserialize(JsonReader, JsonObject))
			{
				UE_LOGF(LogLoreBranchExplorer, Warning,
					"Could not handle CEF invoke 'editorSetArchivedBranchVisibility': could not parse arguments. Args: %ls",
					*InArgs);
				return;
			}

			if (!JsonObject->HasField(TEXT("id")) || !JsonObject->HasField(TEXT("isVisible")))
			{
				UE_LOGF(LogLoreBranchExplorer, Warning,
					"Could not handle CEF invoke 'editorSetArchivedBranchVisibility': missing required arguments. Args: %ls",
					*InArgs);
				return;
			}

			const FString BranchId = JsonObject->GetStringField(TEXT("id"));
			const bool bIsVisible  = JsonObject->GetBoolField(TEXT("isVisible"));

			if (!bIsVisible)
			{
				// Only hide branches that are actually archived (remotely deleted).
				const TSharedPtr<FLoreBranchExplorerBranchData> BranchData = GetBranchData(BranchId);
				if (!BranchData.IsValid() || !BranchData->bDeletedRemote)
				{
					return;
				}

				ArchivedBranches.Remove(BranchId);
				OnSourceControlBranchListChanged.Broadcast(CurrentRepositoryRoot);
			}
			else if (!ArchivedBranches.Contains(BranchId))
			{
				TSharedRef<FBranchInfo> Operation = ISourceControlOperation::Create<FBranchInfo>();
				Operation->SetBranch(BranchId);

				FLoreSourceControlModule::Get().GetProvider().Execute(Operation, TArray<FString>{ CurrentRepositoryRoot }, EConcurrency::Asynchronous,
					FSourceControlOperationComplete::CreateSPLambda(this,
						[this, InRepositoryRoot = CurrentRepositoryRoot](const FSourceControlOperationRef& InOperation, ECommandResult::Type InResult)
						{
							if (InResult != ECommandResult::Succeeded || InRepositoryRoot != CurrentRepositoryRoot)
							{
								return;
							}

							const TMap<FString, FString>& BranchInfo = StaticCastSharedRef<FBranchInfo>(InOperation)->GetBranchInfo();
							if (BranchInfo.IsEmpty())
							{
								return;
							}

							// Proceed only if the branch info is valid and the branch is actually archived.
							const bool bDeletedRemote = BranchInfo.FindRef(ELoreBranchInfoKeys::DeletedRemote).ToBool();
							if (!bDeletedRemote)
							{
								return;
							}

							TSharedPtr<FLoreBranchExplorerBranchData> Shared = MakeShared<FLoreBranchExplorerBranchData>(
								BranchDataFromInfo(InRepositoryRoot, BranchInfo)
							);

							ArchivedBranches.Add(Shared->Id, Shared);
							Branches.Add(Shared->Id, Shared);
							OnSourceControlBranchListChanged.Broadcast(InRepositoryRoot);
						}
					)
				);
			}
		}
		else if (InMethod == TEXT("editorArchiveBranch"))
		{
			const TSharedRef<TJsonReader<>> JsonReader = TJsonReaderFactory<>::Create(InArgs);
			TSharedPtr<FJsonObject> JsonObject;
			if (!FJsonSerializer::Deserialize(JsonReader, JsonObject))
			{
				UE_LOGF(LogLoreBranchExplorer, Warning,
					"Could not handle CEF invoke 'editorArchiveBranch': could not parse arguments. Args: %ls",
					*InArgs);
				return;
			}

			if (!JsonObject->HasField(TEXT("id")))
			{
				UE_LOGF(LogLoreBranchExplorer, Warning,
					"Could not handle CEF invoke 'editorArchiveBranch': missing required arguments. Args: %ls",
					*InArgs);
				return;
			}

			const FString BranchId = JsonObject->GetStringField(TEXT("id"));
			const TSharedPtr<FLoreBranchExplorerBranchData> BranchData = GetBranchData(BranchId);
			if (!BranchData.IsValid())
			{
				UE_LOGF(LogLoreBranchExplorer, Warning,
					"Could not handle CEF invoke 'editorArchiveBranch': branch '%ls' not found.",
					*BranchId);
				return;
			}

			ArchiveBranch(BranchData.ToSharedRef());
		}
		else if (InMethod == TEXT("editorUnarchiveBranch"))
		{
			const TSharedRef<TJsonReader<>> JsonReader = TJsonReaderFactory<>::Create(InArgs);
			TSharedPtr<FJsonObject> JsonObject;
			if (!FJsonSerializer::Deserialize(JsonReader, JsonObject))
			{
				UE_LOGF(LogLoreBranchExplorer, Warning,
					"Could not handle CEF invoke 'editorUnarchiveBranch': could not parse arguments. Args: %ls",
					*InArgs);
				return;
			}

			if (!JsonObject->HasField(TEXT("id")))
			{
				UE_LOGF(LogLoreBranchExplorer, Warning,
					"Could not handle CEF invoke 'editorUnarchiveBranch': missing required arguments. Args: %ls",
					*InArgs);
				return;
			}

			const FString BranchId = JsonObject->GetStringField(TEXT("id"));
			const TSharedPtr<FLoreBranchExplorerBranchData> BranchData = GetBranchData(BranchId);
			if (!BranchData.IsValid())
			{
				UE_LOGF(LogLoreBranchExplorer, Warning,
					"Could not handle CEF invoke 'editorUnarchiveBranch': branch '%ls' not found.",
					*BranchId);
				return;
			}

			UnarchiveBranch(BranchData.ToSharedRef());
		}
		else if (InMethod == TEXT("editorSwitchBranch"))
		{
			const TSharedRef<TJsonReader<>> JsonReader = TJsonReaderFactory<>::Create(InArgs);
			TSharedPtr<FJsonObject> JsonObject;
			if (!FJsonSerializer::Deserialize(JsonReader, JsonObject))
			{
				UE_LOGF(LogLoreBranchExplorer, Warning,
					"Could not handle CEF invoke 'editorSwitchBranch': could not parse arguments. Args: %ls",
					*InArgs);
				return;
			}

			const FString BranchId = JsonObject->HasField(TEXT("id")) ? JsonObject->GetStringField(TEXT("id")) : FString();
			if (BranchId.IsEmpty())
			{
				UE_LOGF(LogLoreBranchExplorer, Warning,
					"Could not handle CEF invoke 'editorSwitchBranch': missing required arguments. Args: %ls",
					*InArgs);
				return;
			}

			// The graph is free to send any id, so resolve it here rather than in the shared Can* checks.
			const TSharedPtr<FLoreBranchExplorerBranchData> BranchData = FindOrFetchBranchData(BranchId);
			if (!BranchData.IsValid())
			{
				UE_LOGF(LogLoreBranchExplorer, Warning,
					"Could not handle CEF invoke 'editorSwitchBranch': branch '%ls' not found.",
					*BranchId);
				LoreSourceControlHandlers::DisplaySourceControlOperationNotification(
					LOCTEXT("BranchNotFound", "Could not find the target branch."),
					SNotificationItem::CS_Fail);
				return;
			}

			SwitchBranch(BranchData.ToSharedRef());
		}
		else if (InMethod == TEXT("editorMergeBranch"))
		{
			const TSharedRef<TJsonReader<>> JsonReader = TJsonReaderFactory<>::Create(InArgs);
			TSharedPtr<FJsonObject> JsonObject;
			if (!FJsonSerializer::Deserialize(JsonReader, JsonObject))
			{
				UE_LOGF(LogLoreBranchExplorer, Warning,
					"Could not handle CEF invoke 'editorMergeBranch': could not parse arguments. Args: %ls",
					*InArgs);
				return;
			}

			const FString BranchId = JsonObject->HasField(TEXT("id")) ? JsonObject->GetStringField(TEXT("id")) : FString();
			if (BranchId.IsEmpty())
			{
				UE_LOGF(LogLoreBranchExplorer, Warning,
					"Could not handle CEF invoke 'editorMergeBranch': missing required arguments. Args: %ls",
					*InArgs);
				return;
			}

			// The graph is free to send any id, so resolve it here rather than in the shared Can* checks.
			const TSharedPtr<FLoreBranchExplorerBranchData> BranchData = FindOrFetchBranchData(BranchId);
			if (!BranchData.IsValid())
			{
				UE_LOGF(LogLoreBranchExplorer, Warning,
					"Could not handle CEF invoke 'editorMergeBranch': branch '%ls' not found.",
					*BranchId);
				LoreSourceControlHandlers::DisplaySourceControlOperationNotification(
					LOCTEXT("BranchNotFound", "Could not find the target branch."),
					SNotificationItem::CS_Fail);
				return;
			}

			FText ErrorMessage;
			if (!CanMergeFromBranch(BranchData, &ErrorMessage))
			{
				LoreSourceControlHandlers::DisplaySourceControlOperationNotification(ErrorMessage, SNotificationItem::CS_None);
				return;
			}

			MergeBranch(BranchData.ToSharedRef(), /*bArchiveSourceAfterMerge=*/false);
		}
		else if (InMethod == TEXT("editorOpenRevisionInHistory"))
		{
			// Silent, the CEF may keep sending it while the feature is disabled
			if (!IsConsolidatedView())
			{
				return;
			}

			const TSharedRef<TJsonReader<>> JsonReader = TJsonReaderFactory<>::Create(InArgs);
			TSharedPtr<FJsonObject> JsonObject;
			if (!FJsonSerializer::Deserialize(JsonReader, JsonObject))
			{
				UE_LOGF(LogLoreBranchExplorer, Warning,
					"Could not handle CEF invoke 'editorOpenRevisionInHistory': could not parse arguments. Args: %ls",
					*InArgs);
				return;
			}

			const FString BranchId = JsonObject->HasField(TEXT("branchId")) ? JsonObject->GetStringField(TEXT("branchId")) : FString();
			const FString RevisionId = JsonObject->HasField(TEXT("revisionId")) ? JsonObject->GetStringField(TEXT("revisionId")) : FString();
			if (BranchId.IsEmpty() || RevisionId.IsEmpty())
			{
				UE_LOGF(LogLoreBranchExplorer, Warning,
					"Could not handle CEF invoke 'editorOpenRevisionInHistory': missing required arguments. Args: %ls",
					*InArgs);
				return;
			}

			// The graph is free to send any id, so resolve it here rather than in the shared Can* checks.
			const TSharedPtr<FLoreBranchExplorerBranchData> BranchData = FindOrFetchBranchData(BranchId);
			if (!BranchData.IsValid())
			{
				UE_LOGF(LogLoreBranchExplorer, Warning,
					"Could not handle CEF invoke 'editorOpenRevisionInHistory': branch '%ls' not found.",
					*BranchId);
				LoreSourceControlHandlers::DisplaySourceControlOperationNotification(
					LOCTEXT("BranchNotFound", "Could not find the target branch."),
					SNotificationItem::CS_Fail);
				return;
			}

			// Fetched synchronously when no history listed it, which blocks the game thread
			const FString RevisionBranchId = LoreSourceControlCached::GetBranchIdFromRevision(CurrentRepositoryRoot, RevisionId, /*bUpdateCache*/true);
			if (RevisionBranchId.IsEmpty())
			{
				UE_LOGF(LogLoreBranchExplorer, Warning,
					"Could not handle CEF invoke 'editorOpenRevisionInHistory': revision '%ls' not found.",
					*RevisionId);
				LoreSourceControlHandlers::DisplaySourceControlOperationNotification(
					LOCTEXT("RevisionNotFound", "Could not find the target revision."),
					SNotificationItem::CS_Fail);
				return;
			}

			// Same rule as the history listing: the branch's own revisions plus its branch point
			const bool bIsHistoryRevision = RevisionBranchId == BranchId || RevisionId == BranchData->BranchPoint;
			if (!bIsHistoryRevision)
			{
				UE_LOGF(LogLoreBranchExplorer, Warning,
					"Could not handle CEF invoke 'editorOpenRevisionInHistory': revision '%ls' belongs to branch '%ls', not to the history of branch '%ls'.",
					*RevisionId, *RevisionBranchId, *BranchId);
			}
			// Only a CEF bug sends it, so it must not go unnoticed during development
			if (!ensureMsgf(bIsHistoryRevision, TEXT("CEF invoke 'editorOpenRevisionInHistory' sent a revision outside the history of the given branch.")))
			{
				return;
			}

			ShowRevisionInView(ELoreBranchExplorerView::RevisionHistory, BranchId, RevisionId);
		}
		else
		{
			UE_LOGF(LogLoreBranchExplorer, Warning, "Could not handle CEF invoke: '%ls'.", *InMethod);
		}
	}

	virtual void DockTabInLayout() override
	{
		FLoreSourceControlModule::Get().RequestBranchExplorerDockedPanelFocus();
		if (UStatusBarSubsystem* StatusBar = GEditor->GetEditorSubsystem<UStatusBarSubsystem>())
		{
			StatusBar->ForceDismissDrawer();
		}
	}

	virtual bool CanCreateBranch(const FString& InRepositoryRoot, FText* OutErrorMessage /* = nullptr */) const override
	{
		return LoreSourceControlHandlers::CanCreateBranch(InRepositoryRoot, OutErrorMessage);
	}

	virtual void CanCreateBranchWithNameAsync(const FString& InRepositoryRoot, const FString& InBranchName, const FOnCanCreateBranch& InCallback) const override
	{
		FText ErrorMessage;
		if (!LoreSourceControlHandlers::CanCreateBranch(InRepositoryRoot, &ErrorMessage))
		{
			InCallback.ExecuteIfBound(false, ErrorMessage);
			return;
		}

		TSharedRef<FBranchInfo> Operation = ISourceControlOperation::Create<FBranchInfo>();
		Operation->SetBranch(InBranchName);

		FLoreSourceControlModule::Get().GetProvider().Execute(Operation, TArray<FString>{ InRepositoryRoot }, EConcurrency::Asynchronous,
			FSourceControlOperationComplete::CreateSPLambda(this,
				[InCallback](const FSourceControlOperationRef& InOperation, ECommandResult::Type InResult)
				{
					if (InResult == ECommandResult::Succeeded)
					{
						const TMap<FString, FString>& BranchInfo = StaticCastSharedRef<FBranchInfo>(InOperation)->GetBranchInfo();

						const bool bDeletedRemote = !BranchInfo.IsEmpty() && BranchInfo.FindRef(ELoreBranchInfoKeys::DeletedRemote).ToBool();
						const bool bDeletedLocal = !BranchInfo.IsEmpty() && BranchInfo.FindRef(ELoreBranchInfoKeys::DeletedLocal).ToBool();
						if (!bDeletedRemote || !bDeletedLocal)
						{
							const FText ErrorMessage = NSLOCTEXT("LoreSourceControlHandlers", "CanCreateBranchAlreadyExists", "Can't create a branch that already exists.");
							InCallback.ExecuteIfBound(false, ErrorMessage);
							return;
						}
					}

					// If failed, this assumes the branch doesn't yet exist.
					InCallback.ExecuteIfBound(true, FText::GetEmpty());
				}
			)
		);
	}

	virtual bool CreateBranch(const FString& InRepositoryRoot, const FString& InBranchName, const FString& InParentBranchId) override
	{
		if (InRepositoryRoot.IsEmpty())
		{
			return false;
		}

		if (!LoreSourceControlHandlers::BackupLocalChanges(/*bInInteractive*/true))
		{
			return false;
		}

		FScopedSlowTask SlowTaskScoped(1.f, LOCTEXT("CreateBranch", "Creating branch..."));
		SlowTaskScoped.MakeDialog();
		SlowTaskScoped.EnterProgressFrame(1.f);

		const bool bResult = LoreSourceControlHandlers::CreateBranch(InRepositoryRoot, InBranchName, InParentBranchId);

		if (bResult && CurrentRepositoryRoot == InRepositoryRoot)
		{
			Refresh();
		}

		if (bResult && CurrentRepositoryRoot == InRepositoryRoot)
		{
			CurrentBranchId = GetBranchId(CurrentRepositoryRoot);
			CurrentRevisionId = GetRevisionId(CurrentRepositoryRoot);
			OnSourceControlBranchSwitched.Broadcast(CurrentRepositoryRoot, CurrentBranchId, CurrentRevisionId);
		}

		return bResult;
	}

	virtual bool CanMergeBranch(const TSharedPtr<FLoreBranchExplorerBranchData> InMergingBranch, FText* OutErrorMessage /* = nullptr */) const override
	{
		if (CurrentRepositoryRoot.IsEmpty())
		{
			return false;
		}

		// Identify the merge source by id so archived branches (which doesn't resolve by name) work.
		const FString* TargetBranch = InMergingBranch.IsValid() ? &InMergingBranch->Id : nullptr;
		if (TargetBranch == nullptr)
		{
			// Check to see if there is any non-personal, non-archived, non-current branch we can merge from.
			const FString LocalBranchId = GetLocalBranchId(CurrentRepositoryRoot);
			if (TSharedPtr<FLoreBranchExplorerBranchData> LocalBranch = GetBranchData(LocalBranchId))
			{
				auto IsValidMergeSource = [LocalBranchId = LocalBranch->Id]
					(const TPair<FString, TSharedPtr<FLoreBranchExplorerBranchData>>& Pair)
					{
						const bool bIsValid = Pair.Value.IsValid();
						if (!bIsValid)
						{
								return false;
						}

						const bool bIsPersonalBranch = Pair.Value->IsPersonal();
						const bool bIsArchivedBranch = Pair.Value->bDeletedRemote;
						const bool bIsCurrentBranch = (Pair.Value->Id == LocalBranchId);
						if (bIsPersonalBranch || bIsArchivedBranch || bIsCurrentBranch)
						{
								return false;
						}

						return true;
					};

				const bool bHasAnySource = Algo::FindByPredicate(Branches, IsValidMergeSource) != nullptr;
				if (!bHasAnySource)
				{
					if (OutErrorMessage != nullptr)
					{
						*OutErrorMessage = NSLOCTEXT("LoreSourceControlHandlers", "CanMergeBranchNoSource", "Can't find any branch to merge from.");
					}
					return false;
				}
			}
		}

		return LoreSourceControlHandlers::CanMergeBranch(CurrentRepositoryRoot, TargetBranch, OutErrorMessage);
	}

	virtual bool CanMergeFromBranch(const TSharedPtr<FLoreBranchExplorerBranchData> InMergingBranch, FText* OutErrorMessage /* = nullptr */) const override
	{
		if (CurrentRepositoryRoot.IsEmpty())
		{
			return false;
		}

		if (InMergingBranch->IsPersonal())
		{
			if (OutErrorMessage != nullptr)
			{
				*OutErrorMessage = NSLOCTEXT("LoreSourceControlHandlers", "CanMergeBranchPersonal", "Can't merge from this branch because it's a personal backup branch.");
			}
			return false;
		}

		const FString LocalBranchId = GetLocalBranchId(CurrentRepositoryRoot);
		if (TSharedPtr<FLoreBranchExplorerBranchData> LocalBranch = GetBranchData(LocalBranchId))
		{
			const bool bIsDifferentBranch = (LocalBranch->Id != InMergingBranch->Id);
			if (!bIsDifferentBranch)
			{
				if (OutErrorMessage != nullptr)
				{
					*OutErrorMessage = NSLOCTEXT("LoreSourceControlHandlers", "CanMergeBranchSameBranch", "Can't merge to same branch.");
				}
				return false;
			}
		}

		return LoreSourceControlHandlers::CanMergeBranch(CurrentRepositoryRoot, &InMergingBranch->Id, OutErrorMessage);
	}

	virtual bool MergeBranch(const TSharedRef<FLoreBranchExplorerBranchData> InMergingBranch, bool bArchiveSourceAfterMerge /* = false */) override
	{
		if (CurrentRepositoryRoot.IsEmpty())
		{
			return false;
		}

		FText ErrorMessage;
		if (!CanMergeBranch(InMergingBranch, &ErrorMessage))
		{
			LoreSourceControlHandlers::DisplaySourceControlOperationNotification(ErrorMessage, SNotificationItem::CS_None);
			return false;
		}

		// Back up local changes
		if (!LoreSourceControlHandlers::BackupLocalChanges(/*bInInteractive*/true))
		{
			return false;
		}

		// Perform merge. Merge by id so archived branches (which doesn't resolve by name) work; this
		// covers both the context-menu "Merge from" (which can target archived branches) and the dialog.
		const bool bMerged = LoreSourceControlHandlers::MergeBranch(CurrentRepositoryRoot, InMergingBranch->Id);

		// Archive the source branch only when the merge succeeded
		if (bMerged && bArchiveSourceAfterMerge)
		{
			ArchiveBranchInternal(CurrentRepositoryRoot, InMergingBranch);
		}

		return bMerged;
	}

	virtual bool CanArchiveBranch(const TSharedRef<FLoreBranchExplorerBranchData> InTargetBranch, FText* OutErrorMessage /* = nullptr */) const override
	{
		if (CurrentRepositoryRoot.IsEmpty())
		{
			return false;
		}

		if (InTargetBranch->bDeletedLocal && InTargetBranch->bDeletedRemote)
		{
			if (OutErrorMessage != nullptr)
			{
				*OutErrorMessage = LOCTEXT("CanArchiveBranchAlreadyArchived", "Branch is already archived.");
			}
			return false;
		}

		const FString DefaultBranchId = LoreSourceControlCached::GetBranchDefaultId(CurrentRepositoryRoot);
		const FString DefaultBranchName = LoreSourceControlCached::GetBranchName(CurrentRepositoryRoot, DefaultBranchId);
		if (InTargetBranch->Id == DefaultBranchId)
		{
			if (OutErrorMessage != nullptr)
			{
				*OutErrorMessage = FText::Format(LOCTEXT("CanArchiveBranchMain", "Branch '{0}' cannot be archived."), FText::FromString(DefaultBranchName));
			}
			return false;
		}

		return LoreSourceControlHandlers::CanArchiveBranch(CurrentRepositoryRoot, InTargetBranch->Id, OutErrorMessage);
	}

	void ArchiveBranchInternal(const FString& InRepositoryRoot, const TSharedRef<FLoreBranchExplorerBranchData> InTargetBranch)
	{
		// Drop any stale visibility override so re-archiving hides the branch again.
		ArchivedBranches.Remove(InTargetBranch->Id);

		// The operation's own Refresh diffs the branch out and reports it.
		LoreSourceControlHandlers::ArchiveBranch(InRepositoryRoot, InTargetBranch->Id);
	}

	virtual void ArchiveBranch(const TSharedRef<FLoreBranchExplorerBranchData> InTargetBranch) override
	{
		if (CurrentRepositoryRoot.IsEmpty())
		{
			return;
		}

		const FText Message = InTargetBranch->IsPersonal()
			? FText::Format(
				LOCTEXT("ArchiveBranchPersonal_ConfirmMessage", "Are you sure you want to archive personal branch '{0}'?\n\nAny pending changes saved on this branch will be permanently lost. Personal branches can't be restored after archiving."),
				GetBranchDisplayName(CurrentRepositoryRoot, InTargetBranch->Id))
			: FText::Format(
				LOCTEXT("ArchiveBranch_ConfirmMessage", "Are you sure you want to archive '{0}'?\n\nIf this branch has never been merged, it will not be recoverable after archiving. If it has been merged, you will be able to restore it later if needed."),
				GetBranchDisplayName(CurrentRepositoryRoot, InTargetBranch->Id));
		const FText Title = LOCTEXT("ArchiveBranch_ConfirmTitle", "Archive Branch");
		if (LoreSourceControlUtils::CanPromptUser() && FMessageDialog::Open(EAppMsgType::YesNo, EAppReturnType::No, Message, Title) != EAppReturnType::Yes)
		{
			return;
		}

		ArchiveBranchInternal(CurrentRepositoryRoot, InTargetBranch);
	}

	virtual bool CanUnarchiveBranch(const TSharedRef<FLoreBranchExplorerBranchData> InTargetBranch, FText* OutErrorMessage /* = nullptr */) const override
	{
		if (CurrentRepositoryRoot.IsEmpty())
		{
			return false;
		}

		if (!InTargetBranch->bDeletedLocal && !InTargetBranch->bDeletedRemote)
		{
			if (OutErrorMessage != nullptr)
			{
				*OutErrorMessage = LOCTEXT("CanUnarchiveBranchNotArchived", "Branch is not archived.");
			}
			return false;
		}
		return LoreSourceControlHandlers::CanUnarchiveBranch(CurrentRepositoryRoot, InTargetBranch->Id, OutErrorMessage);
	}

	virtual void UnarchiveBranch(const TSharedRef<FLoreBranchExplorerBranchData> InTargetBranch) override
	{
		if (CurrentRepositoryRoot.IsEmpty())
		{
			return;
		}

		// Drop any stale visibility override so a later re-archive hides the branch again.
		ArchivedBranches.Remove(InTargetBranch->Id);

		// The operation's own Refresh diffs the branch back in and reports it.
		LoreSourceControlHandlers::UnarchiveBranch(CurrentRepositoryRoot, InTargetBranch->Id);
	}

	virtual FText GetBranchDisplayName(const FString& InRepositoryRoot, const FString& InBranchId) const override
	{
		const FString BranchName = LoreSourceControlCached::GetBranchName(InRepositoryRoot, InBranchId);
		const FString BranchCreatorId = LoreSourceControlCached::GetBranchCreator(InRepositoryRoot, InBranchId);
		const FString BranchCreatorName = FLoreSourceControlModule::Get().GetGuidCache().Get(BranchCreatorId, BranchCreatorId);

		const bool bIsPersonalBranch = (LoreSourceControlCached::GetBranchCategory(InRepositoryRoot, InBranchId) == ID_BranchCategory_Personal);
		if (bIsPersonalBranch)
		{
			return LoreSourceControlUtils::GetPersonalBranchDisplayName(BranchName, BranchCreatorName);
		}
		else
		{
			return FText::FromString(BranchName);
		}
	}

	virtual void SetPersistentExpandedBranchIds(const TArray<FString>& InExpandedBranchIds) override
	{
		ExpandedBranchIds.Add(CurrentRepositoryRoot, InExpandedBranchIds);
		SaveSettingsToDisk(CurrentRepositoryRoot);
	}

	virtual bool GetPersistentExpandedBranchIds(TArray<FString>& OutExpandedBranchIds) const override
	{
		if (ExpandedBranchIds.Contains(CurrentRepositoryRoot))
		{
			OutExpandedBranchIds = ExpandedBranchIds[CurrentRepositoryRoot];
			return true;
		}
		else
		{
			return false;
		}
	}

	virtual TSharedRef<FLoreBranchExplorerFilter> GetViewFilter() override
	{
		if (!ViewFilter.IsValid())
		{
			ViewFilter = MakeShared<FLoreBranchExplorerFilter>();
		}
		return ViewFilter.ToSharedRef();
	}

	virtual TArray<FLoreBranchExplorerUserData> GetPersonalBranchOwners() override
	{
		return PersonalBranchOwners;
	}

	virtual void RequestBranchHistory(const FString& InBranchId) override
	{
		HistoryController->RequestHistory(InBranchId);
	}

	virtual bool RequestNextBranchHistoryPage() override
	{
		return HistoryController->RequestNextPage();
	}

	virtual FString GetBranchHistoryBranchId() const override
	{
		return HistoryController->GetBranchId();
	}

	virtual bool IsBranchHistoryLoading() const override
	{
		return HistoryController->IsLoading();
	}

	virtual FLoreSourceControlBranchExplorerHistoryChanged& OnBranchHistoryChanged() override
	{
		return HistoryController->OnHistoryChanged();
	}

	virtual void SwitchView(ELoreBranchExplorerView InView) override
	{
		if (InView != CurrentView)
		{
			CurrentView = InView;
			OnViewSwitchedDelegate.Broadcast(CurrentView);
		}
	}

	virtual ELoreBranchExplorerView GetCurrentView() const override
	{
		return CurrentView;
	}

	virtual void ShowRevisionInView(ELoreBranchExplorerView InView, const FString& InBranchId, const FString& InRevisionId) override
	{
		// The history shows the selected branch, as when clicked in the tree
		if (InView == ELoreBranchExplorerView::RevisionHistory && InBranchId != GetSelectedBranchId())
		{
			if (const TSharedPtr<FLoreBranchExplorerBranchData> Branch = GetBranchData(InBranchId))
			{
				HighlightBranch(Branch.ToSharedRef());
			}
		}

		SwitchView(InView);
		// After the highlight, which may select the new branch's default revision; a revision already shown keeps the branch it is shown from, as a branch point does
		if (InRevisionId != GetSelectedRevisionId())
		{
			SelectRevision(InBranchId, InRevisionId);
		}
		OnViewRevisionChangedDelegate.Broadcast(InView, InBranchId, InRevisionId);
	}

	virtual void SelectRevision(const FString& InBranchId, const FString& InRevisionId) override
	{
		if (InBranchId != SelectedRevisionBranchId || InRevisionId != SelectedRevisionId)
		{
			SelectedRevisionBranchId = InBranchId;
			SelectedRevisionId = InRevisionId;
			OnSourceControlRevisionSelected.Broadcast(SelectedRevisionBranchId, SelectedRevisionId);
		}
	}

	virtual FString GetSelectedRevisionBranchId() const override
	{
		return SelectedRevisionBranchId;
	}

	virtual FString GetSelectedRevisionId() const override
	{
		return SelectedRevisionId;
	}

	virtual void RequestRevisionDetails(const FString& InBranchId, const FString& InRevisionId) override
	{
		if (CurrentRepositoryRoot.IsEmpty() || InBranchId.IsEmpty() || InRevisionId.IsEmpty())
		{
			return;
		}

		Cache.FindOrAddContext(CurrentRepositoryRoot, InBranchId);
		RevisionDetailsController->RequestDetails(CurrentRepositoryRoot, InBranchId, InRevisionId);
	}

	virtual TSharedPtr<FLoreBranchExplorerRevisionData> FindRevision(const FString& InBranchId, const FString& InRevisionId) const override
	{
		const FLoreBranchExplorerBranchContext* Context = Cache.FindContext(CurrentRepositoryRoot, InBranchId);
		return Context != nullptr ? Context->Revisions.FindRef(InRevisionId) : nullptr;
	}

	virtual bool IsRevisionLoading(const FString& InRevisionId) const override
	{
		return RevisionDetailsController->IsRevisionLoading(CurrentRepositoryRoot, InRevisionId);
	}

	virtual bool IsRevisionFilesLoading(const FString& InRevisionId) const override
	{
		return RevisionDetailsController->IsFilesLoading(CurrentRepositoryRoot, InRevisionId);
	}

	virtual FLoreSourceControlBranchExplorerRevisionSelected& OnRevisionSelected() override
	{
		return OnSourceControlRevisionSelected;
	}

	virtual FLoreSourceControlBranchExplorerRevisionDetailsChanged& OnRevisionDetailsChanged() override
	{
		return RevisionDetailsController->OnDetailsChanged();
	}

	virtual FLoreBranchExplorerViewSwitched& OnViewSwitched() override
	{
		return OnViewSwitchedDelegate;
	}

	virtual FLoreBranchExplorerViewRevisionChanged& OnViewRevisionChanged() override
	{
		return OnViewRevisionChangedDelegate;
	}

	/** Drops the shown history and the selection, which belonged to the previous repository; the cache keeps what was loaded for when it is shown again */
	void ResetRevisions()
	{
		HistoryController->Reset();
		SelectRevision(FString(), FString());
	}

	void LoadSettingsFromDisk(const FString& InRepositoryRoot)
	{
		const FString ProjectId = FLoreSourceControlModule::Get().GetLocalProjectId(InRepositoryRoot);
		if (InRepositoryRoot.Len() > 0 && ProjectId.Len() > 0)
		{
			ULoreBranchExplorerUserSettings* Settings = GetMutableDefault<ULoreBranchExplorerUserSettings>();
			Settings->bShowAllPersonalBranches = false;
			Settings->ShownPersonalBranchOwnerIds.Reset();
			Settings->ExpandedBranchIds.Reset();
			Settings->LoadSettings(ProjectId);

			TSharedRef<FLoreBranchExplorerFilter> Filter = GetViewFilter();
			Filter->bShowAllPersonalBranches = Settings->bShowAllPersonalBranches;
			Filter->ShownPersonalBranchOwners.Reset();
			// Populate with ID-only entries; DisplayName filled after branch list processing
			for (const FString& UserId : Settings->ShownPersonalBranchOwnerIds)
			{
				FLoreBranchExplorerUserData Entry;
				Entry.Id = UserId;
				Filter->ShownPersonalBranchOwners.Add(Entry);
			}

			ExpandedBranchIds.Add(InRepositoryRoot, Settings->ExpandedBranchIds);
		}
	}

	void SyncFilterWithBranchList()
	{
		// Fill display names and remote users not in current list
		TSharedRef<FLoreBranchExplorerFilter> Filter = GetViewFilter();
		Filter->ShownPersonalBranchOwners.RemoveAll(
			[this](FLoreBranchExplorerUserData& Entry)
			{
				const FLoreBranchExplorerUserData* Found = PersonalBranchOwners.FindByPredicate(
					[&Entry](const FLoreBranchExplorerUserData& Owner) { return Owner.Id == Entry.Id; });
				if (Found)
				{
					Entry.DisplayName = Found->DisplayName;
					return false; // Keep
				}
				return true; // Remove: owner no longer in branch list
			});
	}

	void SaveSettingsToDisk(const FString& InRepositoryRoot)
	{
		const FString ProjectId = FLoreSourceControlModule::Get().GetLocalProjectId(InRepositoryRoot);
		if (InRepositoryRoot.Len() > 0 && ProjectId.Len() > 0)
		{
			ULoreBranchExplorerUserSettings* Settings = GetMutableDefault<ULoreBranchExplorerUserSettings>();
			const TSharedRef<FLoreBranchExplorerFilter> Filter = GetViewFilter();
			Settings->bShowAllPersonalBranches = Filter->bShowAllPersonalBranches;
			Settings->ShownPersonalBranchOwnerIds.Reset();
			for (const FLoreBranchExplorerUserData& User : Filter->ShownPersonalBranchOwners)
			{
				Settings->ShownPersonalBranchOwnerIds.Add(User.Id);
			}
			if (const TArray<FString>* Ids = ExpandedBranchIds.Find(InRepositoryRoot))
			{
				Settings->ExpandedBranchIds = *Ids;
			}
			else
			{
				Settings->ExpandedBranchIds.Reset();
			}
			Settings->SaveSettings(ProjectId);
		}
	}

private:
	/** The state DoRefresh diffs: captured once before RebuildBranchList and once after. */
	struct FBranchListSnapshot
	{
		FString CurrentBranchId;
		FString CurrentRevisionId;
		/** Archived branches are left out, so a remote archive or restore of one reaches the create / delete diff. */
		TSet<FString> LiveBranchIds;
		/** Archived branches are kept in, so restoring one reads as a branch coming back rather than a first commit. */
		TSet<FString> KnownBranchIds;
		TMap<FString, FString> LocalHeads;
		TMap<FString, FString> RemoteHeads;
	};

	/** Reads Branches as it stands, so the caller decides which side of RebuildBranchList it lands on. */
	FBranchListSnapshot CaptureBranchListSnapshot(const FString& InCurrentBranchId, const FString& InCurrentRevisionId) const
	{
		FBranchListSnapshot Snapshot;
		Snapshot.CurrentBranchId = InCurrentBranchId;
		Snapshot.CurrentRevisionId = InCurrentRevisionId;

		for (const TPair<FString, TSharedPtr<FLoreBranchExplorerBranchData>>& Entry : Branches)
		{
			const TSharedPtr<FLoreBranchExplorerBranchData>& Branch = Entry.Value;

			// Revealing an archived branch only affects display, so it must not decide whether the branch
			// counts as existing - otherwise a remote archive or restore of it never reaches the diff.
			const bool bIsLiveBranch = !Branch->bDeletedRemote;

			// An archived branch's cached heads are frozen at reveal time, so only compare heads for
			// live branches - plus the one we are synced to, which can be committed to and restored.
			const bool bTrackHeads = bIsLiveBranch || (Branch->Id == InCurrentBranchId);

			if (bIsLiveBranch)
			{
				Snapshot.LiveBranchIds.Emplace(Branch->Id);
			}

			Snapshot.KnownBranchIds.Emplace(Entry.Key);

			if (bTrackHeads)
			{
				Snapshot.LocalHeads.Add(Branch->Id, Branch->HeadLocal);
				Snapshot.RemoteHeads.Add(Branch->Id, Branch->HeadRemote);
			}
		}

		return Snapshot;
	}

	/** Reads Branches, which RebuildBranchList just refreshed, so it lines up with the new heads. */
	FString GetBranchPoint(const FString& InBranchId) const
	{
		const TSharedPtr<FLoreBranchExplorerBranchData> BranchData = GetBranchData(InBranchId);
		return BranchData.IsValid() ? BranchData->BranchPoint : FString();
	}

	/** Doubles as the reconciliation path for a push whose notification never arrived. */
	void BroadcastCommittedBranches(const FBranchListSnapshot& InSnapshotOld, const FBranchListSnapshot& InSnapshotNew)
	{
		// Keyed by branch so a head that merely became known can be told apart from one that moved:
		// only the latter is a commit.
		auto HasBranchCommitted = [](const TMap<FString, FString>& InOldHeads, const FString& InBranchId, const FString& InNewHead) -> bool
		{
			const FString* OldHead = InOldHeads.Find(InBranchId);
			return OldHead != nullptr && !OldHead->IsEmpty() && !InNewHead.IsEmpty() && *OldHead != InNewHead;
		};

		// Creating a branch and committing to it can land in the same refresh, leaving no earlier head for
		// HasBranchCommitted to see move. Creating one without committing leaves its head on the branch
		// point, so that is what separates the two cases.
		auto HasBranchFirstCommit = [](const TSet<FString>& InOldKnownBranchIds, const FString& InBranchId, const FString& InNewHead, const FString& InBranchPoint) -> bool
		{
			return !InNewHead.IsEmpty() && InNewHead != InBranchPoint && !InOldKnownBranchIds.Contains(InBranchId);
		};

		for (const TPair<FString, FString>& LocalHead : InSnapshotNew.LocalHeads)
		{
			// On connect and open every branch is unknown, so skip the check there rather than report a
			// first commit for the whole list.
			const bool bIsFirstCommit = InSnapshotOld.LiveBranchIds.Num() > 0
				&& HasBranchFirstCommit(InSnapshotOld.KnownBranchIds, LocalHead.Key, LocalHead.Value, GetBranchPoint(LocalHead.Key));

			const bool bHasCommitted = HasBranchCommitted(InSnapshotOld.LocalHeads, LocalHead.Key, LocalHead.Value);

			if (bIsFirstCommit || bHasCommitted)
			{
				OnSourceControlBranchCommitted.Broadcast(CurrentRepositoryRoot, LocalHead.Key, LocalHead.Value);
			}
		}
	}

	/**
	 * Archived branches stay out of the branch list until the user makes them visible, so fall back to a
	 * synchronous BranchInfo when the id misses the cache. Blocks the game thread; user-driven calls only.
	 */
	TSharedPtr<FLoreBranchExplorerBranchData> FindOrFetchBranchData(const FString& InBranchId)
	{
		if (TSharedPtr<FLoreBranchExplorerBranchData> BranchData = GetBranchData(InBranchId))
		{
			return BranchData;
		}

		UE_LOGF(LogLoreBranchExplorer, Verbose, "Branch '%ls' is not cached, requesting its info.", *InBranchId);

		TSharedRef<FBranchInfo> Operation = ISourceControlOperation::Create<FBranchInfo>();
		Operation->SetBranch(InBranchId);

		if (FLoreSourceControlModule::Get().GetProvider().Execute(Operation, TArray<FString>{ CurrentRepositoryRoot }) != ECommandResult::Succeeded)
		{
			return TSharedPtr<FLoreBranchExplorerBranchData>();
		}

		return GetBranchData(InBranchId);
	}

	void RebuildBranchList()
	{
		// The list never returns archived branches, so the selected one is carried over from the last rebuild
		const TSharedPtr<FLoreBranchExplorerBranchData> PreviousSelectedBranch = GetBranchData(SelectedBranchId);

		Branches.Empty();
		PersonalBranchOwners.Empty();

		if (CurrentRepositoryRoot.Len() > 0)
		{
			// Add archived branches first so active branches overwrite them if IDs ever collide.
			for (const TPair<FString, TSharedPtr<FLoreBranchExplorerBranchData>>& Entry : ArchivedBranches)
			{
				Branches.Add(Entry.Key, Entry.Value);
			}

			CurrentBranchId = GetBranchId(CurrentRepositoryRoot);
			CurrentRevisionId = GetRevisionId(CurrentRepositoryRoot);

			const FString CurrentUserId = LoreSourceControlCached::GetUserId();

			TArray<FLoreSourceControlBranchRef> CachedBranchList = LoreSourceControlCached::GetBranches(CurrentRepositoryRoot);

			for (const FLoreSourceControlBranchRef& CachedBranchRef : CachedBranchList)
			{
				FLoreBranchExplorerBranchData BranchData = BranchDataFromRef(*CachedBranchRef);

				// If a branch is restored by someone else, restart its visibility
				if (!BranchData.bDeletedRemote)
				{
					ArchivedBranches.Remove(BranchData.Id);
				}

				Branches.Add(BranchData.Id, MakeShared<FLoreBranchExplorerBranchData>(BranchData));

				if (BranchData.IsPersonal() && BranchData.CreatedBy.Id != CurrentUserId)
				{
					PersonalBranchOwners.AddUnique(BranchData.CreatedBy);
				}
			}

			if (PreviousSelectedBranch.IsValid() && !Branches.Contains(SelectedBranchId))
			{
				Branches.Add(SelectedBranchId, PreviousSelectedBranch);
				if (!PreviousSelectedBranch->bDeletedRemote)
				{
					RequestSelectedBranchInfo();
				}
			}
		}

		Algo::SortBy(PersonalBranchOwners, [](const FLoreBranchExplorerUserData& Data) { return Data.DisplayName; });
		SyncFilterWithBranchList();
	}

private:
	/** Whether Lore is available */
	bool bIsAvailableLore = false;
	/** Whether we are in Rewound state or not */
	bool bIsRewound = false;
	/** Branch collection */
	TMap<FString, TSharedPtr<FLoreBranchExplorerBranchData>> Branches;
	/** Archived branches the user has chosen to keep visible; re-injected into Branches on every rebuild */
	TMap<FString, TSharedPtr<FLoreBranchExplorerBranchData>> ArchivedBranches;
	/** Branch highlighted in the consolidated view, empty for the local branch; listed even once archived, which the graph is never told about */
	FString SelectedBranchId;
	/** The selected branch whose info is being requested, to tell whether it was archived or is gone */
	FString SelectedBranchInfoRequestId;
	/** For each project, which branches are expanded in the branch tree? */
	TMap<FString, TArray<FString>> ExpandedBranchIds;
	FString CurrentRepositoryRoot;
	FString CurrentBranchId;
	FString CurrentRevisionId;
	/** Delegates we broadcast */
	FLoreSourceControlAvailable OnSourceControlAvailable;
	FLoreSourceControlUnavailable OnSourceControlUnavailable;
	FLoreSourceControlModuleChanged OnSourceControlModuleChanged;
	FLoreSourceControlBranchListChanged OnSourceControlBranchListChanged;
	FLoreSourceControlBranchHighlighted OnSourceControlBranchHighlighted;
	FLoreSourceControlBranchSwitched OnSourceControlBranchSwitched;
	FLoreSourceControlBranchSynced OnSourceControlBranchSynced;
	FLoreSourceControlBranchCreated OnSourceControlBranchCreated;
	FLoreSourceControlBranchDeleted OnSourceControlBranchDeleted;
	FLoreSourceControlBranchCommitted OnSourceControlBranchCommitted;
	FLoreSourceControlBranchPushed OnSourceControlBranchPushed;
	FLoreSourceControlCultureChanged OnSourceControlCultureChanged;
	FLoreSourceControlRewoundStateChanged OnSourceControlRewoundStateChanged;
	FLoreSourceControlBranchExplorerRevisionSelected OnSourceControlRevisionSelected;
	FLoreBranchExplorerViewSwitched OnViewSwitchedDelegate;
	FLoreBranchExplorerViewRevisionChanged OnViewRevisionChangedDelegate;
	/** Delegate we listen */
	FTSTicker::FDelegateHandle TickHandle;
	FDelegateHandle ProjectsChangedHandle;
	FDelegateHandle BranchCreatedHandle;
	FDelegateHandle BranchDeletedHandle;
	FDelegateHandle BranchPushedHandle;
	FDelegateHandle OnCultureChangedHandle;
	/** The main repository root */
	FString RepositoryRoot;
	/** The filter state of the branch explorer */
	TSharedPtr<FLoreBranchExplorerFilter> ViewFilter;
	/** Cache of Lore users taken from collected branches, used for filtering */
	TArray<FLoreBranchExplorerUserData> PersonalBranchOwners;
	/** Drives the persistent toast shown when the currently-synced branch is remotely archived */
	FArchivedBranchToastNotifier ArchivedBranchToast;
	/** What was loaded of every repository shown, filled by the history and revision details controllers */
	FLoreSourceControlBranchExplorerCache Cache;
	TSharedRef<FLoreSourceControlBranchExplorerHistoryController> HistoryController;
	TSharedRef<FLoreSourceControlBranchExplorerRevisionDetailsController> RevisionDetailsController;
	ELoreBranchExplorerView CurrentView = ELoreBranchExplorerView::RevisionHistory;
	FString SelectedRevisionBranchId;
	FString SelectedRevisionId;
};

TSharedRef<ILoreSourceControlBranchExplorerController> LoreSourceControlBranchExplorerController::Get()
{
	static TSharedPtr<ILoreSourceControlBranchExplorerController> Controller = MakeShared<FLoreSourceControlBranchExplorerController>();
	return Controller.ToSharedRef();
}

#undef LOCTEXT_NAMESPACE
