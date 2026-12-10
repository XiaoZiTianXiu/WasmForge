// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "LoreAssetsTracker.h"
#include "LoreSourceControlModule.h"
#include "LoreSourceControlPublicOperations.h"
#include "LoreSourceControlUtils.h"

#include "Logging/LogMacros.h"
#include "ISourceControlModule.h"
#include "SourceControlHelpers.h"
#include "SourceControlOperations.h"
#include "SourceControlProviders.h"
#include "SourceControlWindows.h"
#include "Framework/Notifications/NotificationManager.h"
#include "Framework/Application/SlateApplication.h"
#include "Widgets/Notifications/SNotificationList.h"
#include "Editor.h"
#include "Editor/UnrealEdEngine.h"
#include "Editor/TransBuffer.h"
#include "Dialogs/Dialogs.h"
#include "Engine/World.h"
#include "EngineAnalytics.h"
#include "UnrealEdGlobals.h"
#include "Misc/PackageName.h"
#include "Developer/UnsavedAssetsTracker/Source/Public/UnsavedAssetsTrackerModule.h"

#define LOCTEXT_NAMESPACE "LoreAssetsTracker"

DEFINE_LOG_CATEGORY_STATIC(LogLoreAssetsTracker, Log, All);

// The order of callbacks can differ on the type of action performed by the user.
// Here are some examples.
//
// * Edit a property in the Details panel of an actor.
//	 - (mouse release)
//	 - OnTransactionStateChanged::PostTransactionFinalized
//	 - OnPreUnsavedAssetAutoCheckout
//	 - OnPostUnsavedAssetAutoCheckout or OnPostUnsavedAssetAutoCheckoutFailure
//
// * Edit an actor in the viewport by dragging it.
//	 - OnPreUnsavedAssetAutoCheckout
//	 - OnPostUnsavedAssetAutoCheckout or OnPostUnsavedAssetAutoCheckoutFailure
//	 - (mouse release)
//	 - OnTransactionStateChanged::PostTransactionFinalized
//
// The tracker should be able to handle both.

FLoreAssetsTracker::FLoreAssetsTracker()
{
}

FLoreAssetsTracker::~FLoreAssetsTracker()
{
	if (GEditor != nullptr && GEditor->Trans != nullptr)
	{
		UTransBuffer* TransBuffer = CastChecked<UTransBuffer>(GEditor->Trans);
		TransBuffer->OnTransactionStateChanged().RemoveAll(this);
		TransBuffer->OnUndoBufferChanged().RemoveAll(this);
		TransBuffer->OnRedo().RemoveAll(this);
		TransBuffer->OnUndo().RemoveAll(this);

		FUnsavedAssetsTrackerModule::Get().PostUnsavedAssetAutoCheckoutCancel.RemoveAll(this);
		FUnsavedAssetsTrackerModule::Get().PostUnsavedAssetAutoCheckoutFailure.RemoveAll(this);
		FUnsavedAssetsTrackerModule::Get().PostUnsavedAssetAutoCheckout.RemoveAll(this);
		FUnsavedAssetsTrackerModule::Get().PreUnsavedAssetAutoCheckout.RemoveAll(this);
		FUnsavedAssetsTrackerModule::Get().OnUnsavedAssetAdded.RemoveAll(this);
	}
}

void FLoreAssetsTracker::Tick()
{
	static bool bOnce = true;
	
	if (bOnce && GEditor != nullptr && GEditor->Trans != nullptr)
	{
		// Register for the "MarkPackageDirty" callback to catch packages that have been modified and need to be saved
		FUnsavedAssetsTrackerModule::Get().OnUnsavedAssetAdded.AddSP(this, &FLoreAssetsTracker::OnUnsavedAssetAdded);
		FUnsavedAssetsTrackerModule::Get().PreUnsavedAssetAutoCheckout.AddSP(this, &FLoreAssetsTracker::OnPreUnsavedAssetAutoCheckout);
		FUnsavedAssetsTrackerModule::Get().PostUnsavedAssetAutoCheckout.AddSP(this, &FLoreAssetsTracker::OnPostUnsavedAssetAutoCheckoutSuccess);
		FUnsavedAssetsTrackerModule::Get().PostUnsavedAssetAutoCheckoutFailure.AddSP(this, &FLoreAssetsTracker::OnPostUnsavedAssetAutoCheckoutFailure);
		FUnsavedAssetsTrackerModule::Get().PostUnsavedAssetAutoCheckoutCancel.AddSP(this, &FLoreAssetsTracker::OnPostUnsavedAssetAutoCheckoutCancel);

		UTransBuffer* TransBuffer = CastChecked<UTransBuffer>(GEditor->Trans);
		TransBuffer->OnUndo().AddSP(this, &FLoreAssetsTracker::OnUndo);
		TransBuffer->OnRedo().AddSP(this, &FLoreAssetsTracker::OnRedo);
		TransBuffer->OnUndoBufferChanged().AddSP(this, &FLoreAssetsTracker::OnUndoBufferChanged);
		TransBuffer->OnTransactionStateChanged().AddSP(this, &FLoreAssetsTracker::OnTransactionStateChanged);

		bOnce = false;
	}

	// If the user made changes while offline, inform them that's dangerous.
	if (bMadeChangesWhileOffline && !bShownChangesWhileOfflineDialog)
	{
		const bool bIsInteracting = FSlateApplication::Get().HasAnyMouseCaptor() || FSlateApplication::Get().IsDragDropping() || GUnrealEd->IsUserInteracting();
		if (!bIsInteracting)
		{
			ShowChangesWhileOfflineWindow();
			bMadeChangesWhileOffline = false;
		}
	}

	if (bShownChangesWhileOfflineDialog)
	{
		const bool bSourceControlAvailable = ISourceControlModule::Get().IsEnabled() && ISourceControlModule::Get().GetProvider().IsAvailable();
		if (bSourceControlAvailable)
		{
			// If no longer offline, reset the 'offline' dialog flags.
			bMadeChangesWhileOffline = false;
			bShownChangesWhileOfflineDialog = false;
		}
	}

	// If the user made changes while rewound, inform them that's dangerous.
	if (bMadeChangesWhileRewound && !bShownChangesWhileRewoundDialog)
	{
		const bool bIsInteracting = FSlateApplication::Get().HasAnyMouseCaptor() || FSlateApplication::Get().IsDragDropping() || GUnrealEd->IsUserInteracting();
		if (!bIsInteracting)
		{
			ShowChangesWhileRewoundWindow();
			bMadeChangesWhileRewound = false;
		}
	}
		
	if (bShownChangesWhileRewoundDialog)
	{
		bool bIsRewound = IsRewound();
		if (!bIsRewound)
		{
			// If no longer rewound, reset the 'rewound' dialog flags.
			bMadeChangesWhileRewound = false;
			bShownChangesWhileRewoundDialog = false;
		}
	}

	// What's going on here?
	// - Iterate all transactions.
	// - Is the transaction still busy? Continue.
	// - Is any of its associated CheckOutOperations still busy? Continue.
	// - If all and everyone is done, check if one or more of the CheckOutOperations failed.
	//   * If so, undo the transaction.
	//   * If not, remove the placed undo barrier for the transaction.
	// - Keep TransactionData and Operations in case of Undo, or clean them up if removed.
	TArray<FString> TransactionsToRemove;
	for (int32 Idx = 0, Count = Transactions.Num(); Idx < Count; ++Idx)
	{
		FTransactionData& TransactionData = Transactions[Idx];

		FString& TransactionId = TransactionData.TransactionId;
		if (TransactionData.bFinished || TransactionData.bCanceled)
		{
			if (TransactionData.bCheckout)
			{
				// There is one or more checkouts associated with this transaction.
				// Are they all finished?
				if (TransactionData.Pending.IsEmpty())
				{
					// If the transaction was finished (not canceled) and any of the checkouts failed,
					// we roll back the transaction. If it was canceled, there is nothing to undo as
					// the transaction won't be in the undo buffer.
					if (TransactionData.bFinished && TransactionData.Failure.Num() > 0)
					{
						bool bSucceeded = UndoOperation(TransactionId, TransactionData.BarrierPosition);

						// Gather all the files that failed to check out.
						TArray<FString> Files;
						for (FSourceControlOperationRef& Operation : TransactionData.Failure)
						{
							Files.Append(Operations[Operation].Files);
						}

						// Report a (single) warning.
						if (FSourceControlOperationRef* Operation = TransactionData.Failure.FindArbitraryElement())
						{
							UndoWarning(Files, *Operation);
						}

						// Record the event.
						RecordUndoEvent(bSucceeded);
					}
					else
					{
						UndoBarrier(TransactionId, TransactionData.BarrierPosition);
					}

					TransactionsToRemove.Add(TransactionId);
				}
			}
			else
			{
				TransactionsToRemove.Add(TransactionId);
			}
		}
	}

	for (const FString& TransactionId : TransactionsToRemove)
	{
		// If the transaction is still in the undo stack, do not remove it as future CheckOut
		// operations could still become associated with it and we need to know that it's
		// already finished.
		if (!UndoStackTransactions.Contains(TransactionId))
		{
			auto TransactionsWithSuchId = [TransactionId](const FTransactionData& Current) {
				return Current.TransactionId == TransactionId;
			};

			// Get each instance of such TransactionId if any
			int32 Idx = INDEX_NONE;
			while ((Idx = Transactions.IndexOfByPredicate(TransactionsWithSuchId)) != INDEX_NONE)
			{
				// Clean the transaction and its related operations before removing it to make sure to free resources.
				FTransactionData& TransactionData = Transactions[Idx];

				for (FSourceControlOperationRef& Operation : TransactionData.Success)
				{
					Operations.Remove(Operation);
				}
				for (FSourceControlOperationRef& Operation : TransactionData.Failure)
				{
					Operations.Remove(Operation);
				}
				for (FSourceControlOperationRef& Operation : TransactionData.Cancel)
				{
					Operations.Remove(Operation);
				}

				TransactionData.Success.Empty();
				TransactionData.Failure.Empty();
				TransactionData.Cancel.Empty();
				TransactionData.BarrierPosition = -1;
				TransactionData.bCheckout = false;
				Transactions.RemoveAt(Idx, EAllowShrinking::No);
			}

			UE_LOGF(LogLoreAssetsTracker, VeryVerbose, "(%ls) TRANSACTION REMOVED", *TransactionId);
		}
	}
}

void FLoreAssetsTracker::SetAutoUndoOnFailedCheckout(bool InAutoUndoOnFailedCheckout)
{
	if (bAutoUndoOnFailedCheckout != InAutoUndoOnFailedCheckout)
	{
		UE_LOGF(LogLoreAssetsTracker, VeryVerbose, "Setting bAutoUndoOnFailedCheckout: %ls", InAutoUndoOnFailedCheckout ? TEXT("true") : TEXT("false"));
		bAutoUndoOnFailedCheckout = InAutoUndoOnFailedCheckout;
	}
}

bool FLoreAssetsTracker::IsEnabled() const
{
	if ((GEditor == nullptr) || (GEditor->Trans == nullptr))
	{
		return false;
	}

	const bool bLoreIsActive = (USourceControlHelpers::CurrentProvider() == SourceControlProviders::GetLoreProviderName());
	if (!bLoreIsActive)
	{
		return false;
	}

	const bool bLoreIsRewound = IsRewound();
	if (bLoreIsRewound)
	{
		return false;
	}

	return bAutoUndoOnFailedCheckout;
}

bool FLoreAssetsTracker::IsRewound(const FString& InPath /* = TEXT("") */) const
{
	return FLoreSourceControlModule::Get().GetClientInfo().IsLocalRewound(InPath);
}

void FLoreAssetsTracker::OnUnsavedAssetAdded(const FString& FileAbsPathname)
{
	const bool bLoreIsActive = (USourceControlHelpers::CurrentProvider() == SourceControlProviders::GetLoreProviderName());
	if (!bLoreIsActive)
	{
		return;
	}

	if (NumTransactionsBusy > 0) // Is it a user interaction?
	{
		// If SourceControl is unavailable, check if user is making changes.
		const bool bSourceControlUnavailable = ISourceControlModule::Get().IsEnabled() && !ISourceControlModule::Get().GetProvider().IsAvailable();
		if (bSourceControlUnavailable)
		{
			bMadeChangesWhileOffline = true;
		}

		// If SourceControl is available, check if user is making changes while rewound.
		const bool bSourceControlAvailable = !bSourceControlUnavailable;
		if (bSourceControlAvailable)
		{
			const bool bLoreIsRewound = IsRewound(FileAbsPathname);
			if (bLoreIsRewound)
			{
				bMadeChangesWhileRewound = true;
			}
		}
	}

	FLoreSourceControlModule::Get().GetProvider().UpdateSavesCache(TArray<FString>{ FileAbsPathname }, TArray<FString>());
}

void FLoreAssetsTracker::OnPreUnsavedAssetAutoCheckout(const FString& FileAbsPathname, FSourceControlOperationRef& CheckOutOperation)
{
	const bool bEnabled = IsEnabled();
	if (!bEnabled)
	{
		return;
	}

	const FGuid TransactionGuid = GEditor->Trans->GetUndoContext(false).TransactionId;
	if (!TransactionGuid.IsValid())
	{
		return;
	}

	// Is this the first time we see this CheckOutOperation?
	// Track it. Note that there can be multiple CheckOutOperations for the same TransactionId!
	if (FOperationData* ExistingOperationData = Operations.Find(CheckOutOperation))
	{
		// Add to existing operation data.
		ExistingOperationData->RefCount++;
		ExistingOperationData->Files.Add(FileAbsPathname);
	}
	else
	{
		FString TransactionId = TransactionGuid.ToString();
		UE_LOGF(LogLoreAssetsTracker, Verbose, "(%ls) CHECKOUT OPERATION STARTED", *TransactionId);

		// Add new operation data.
		FOperationData OperationData;
		OperationData.TransactionId = TransactionId;
		OperationData.RefCount = 1;
		OperationData.Files.Add(FileAbsPathname);
		Operations.Add(CheckOutOperation, OperationData);

		// Add to transaction data.
		if (FTransactionData* TransactionData = FindTransactionData(TransactionId))
		{
			// If this is the first CheckOut operation for this transaction, set an UndoBarrier.
			if (!TransactionData->bCheckout)
			{
				UE_LOGF(LogLoreAssetsTracker, VeryVerbose, "(%ls) Setting undo barrier: Queue Length: %d, Undo Count:%d, CurrentUndoBarrier at: %d", *TransactionId, GEditor->Trans->GetQueueLength(), GEditor->Trans->GetUndoCount(), GEditor->Trans->GetCurrentUndoBarrier());

				int32 OldUndoBarrierPosition = GEditor->Trans->GetCurrentUndoBarrier();
				int32 NewUndoBarrierPosition = GEditor->Trans->GetQueueLength() - GEditor->Trans->GetUndoCount();
				if (OldUndoBarrierPosition == -1 || NewUndoBarrierPosition != OldUndoBarrierPosition)
				{
					GEditor->Trans->SetUndoBarrier();
				}

				UE_LOGF(LogLoreAssetsTracker, VeryVerbose, "(%ls) Undo barrier set: Queue Length: %d, Undo Count:%d, CurrentUndoBarrier at: %d", *TransactionId, GEditor->Trans->GetQueueLength(), GEditor->Trans->GetUndoCount(), NewUndoBarrierPosition);

				TransactionData->BarrierPosition = NewUndoBarrierPosition;
				TransactionData->bCheckout = true;
			}

			TransactionData->Pending.Add(CheckOutOperation);
		}
	}
}

void FLoreAssetsTracker::OnPostUnsavedAssetAutoCheckoutSuccess(const FString& FileAbsPathname, FSourceControlOperationRef const& CheckOutOperation)
{
	// A lock could be obtained.

	const bool bEnabled = IsEnabled();
	if (!bEnabled)
	{
		return;
	}

	if (FOperationData* OperationData = Operations.Find(CheckOutOperation))
	{
		OperationData->RefCount--;
		if (OperationData->RefCount == 0)
		{
			UE_LOGF(LogLoreAssetsTracker, Verbose, "(%ls) CHECKOUT OPERATION SUCCEEDED", *OperationData->TransactionId);

			if (FTransactionData* TransactionData = FindTransactionData(OperationData->TransactionId))
			{
				TransactionData->Pending.Remove(CheckOutOperation);
				TransactionData->Success.Add(CheckOutOperation);
			}
		}
	}
}

void FLoreAssetsTracker::OnPostUnsavedAssetAutoCheckoutFailure(const FString& FileAbsPathname, FSourceControlOperationRef const& CheckOutOperation)
{
	// A lock could NOT be obtained!

	const bool bEnabled = IsEnabled();
	if (!bEnabled)
	{
		return;
	}

	if (FOperationData* OperationData = Operations.Find(CheckOutOperation))
	{
		OperationData->RefCount--;
		if (OperationData->RefCount == 0)
		{
			UE_LOGF(LogLoreAssetsTracker, Verbose, "(%ls) CHECKOUT OPERATION FAILED", *OperationData->TransactionId);

			if (FTransactionData* TransactionData = FindTransactionData(OperationData->TransactionId))
			{
				TransactionData->Pending.Remove(CheckOutOperation);
				TransactionData->Failure.Add(CheckOutOperation);
			}
		}
	}
}

void FLoreAssetsTracker::OnPostUnsavedAssetAutoCheckoutCancel(const FString& FileAbsPathname, FSourceControlOperationRef const& CheckOutOperation)
{
	// A lock was not necessary!

	const bool bEnabled = IsEnabled();
	if (!bEnabled)
	{
		return;
	}

	if (FOperationData* OperationData = Operations.Find(CheckOutOperation))
	{
		OperationData->RefCount--;
		if (OperationData->RefCount == 0)
		{
			UE_LOGF(LogLoreAssetsTracker, Verbose, "(%ls) CHECKOUT OPERATION CANCELED", *OperationData->TransactionId);

			if (FTransactionData* TransactionData = FindTransactionData(OperationData->TransactionId))
			{
				TransactionData->Pending.Remove(CheckOutOperation);
				TransactionData->Cancel.Add(CheckOutOperation);
			}
		}
	}
}

void FLoreAssetsTracker::OnUndoBufferChanged()
{
	UndoStackTransactions.Empty();
	for (int32 Idx = 0; Idx < GEditor->Trans->GetQueueLength(); Idx++)
	{
		UndoStackTransactions.Add(GEditor->Trans->GetTransaction(Idx)->GetId().ToString());
	}
}

void FLoreAssetsTracker::OnTransactionStateChanged(const FTransactionContext& InTransactionContext, const ETransactionStateEventType InTransactionState)
{
	FString TransactionId = InTransactionContext.TransactionId.ToString();

	if (InTransactionState == ETransactionStateEventType::TransactionStarted)
	{
		FTransactionData TransactionData;
		TransactionData.TransactionId = TransactionId;
		Transactions.Add(TransactionData);

		NumTransactionsBusy++;
		UE_LOGF(LogLoreAssetsTracker, VeryVerbose, "(%ls) TRANSACTION STARTED", *TransactionId);
	}
	if (InTransactionState == ETransactionStateEventType::PostTransactionFinalized)
	{
		if (FTransactionData* TransactionData = FindTransactionData(TransactionId))
		{
			check(!TransactionData->bCanceled);
			TransactionData->bFinished = true;
		}

		NumTransactionsBusy--;
		UE_LOGF(LogLoreAssetsTracker, VeryVerbose, "(%ls) TRANSACTION FINISHED", *TransactionId);
	}
	if (InTransactionState == ETransactionStateEventType::TransactionCanceled)
	{
		if (FTransactionData* TransactionData = FindTransactionData(TransactionId))
		{
			check(!TransactionData->bFinished);
			TransactionData->bCanceled = true;
		}

		NumTransactionsBusy--;
		UE_LOGF(LogLoreAssetsTracker, VeryVerbose, "(%ls) TRANSACTION CANCELED", *TransactionId);
	}
}

bool FLoreAssetsTracker::UndoOperation(const FString& TransactionId, int32 BarrierPosition)
{
	check(GEditor != nullptr);
	check(GEditor->Trans != nullptr);

	UE_LOGF(LogLoreAssetsTracker, Verbose, "(%ls) UNDO STARTED, Barrier position: %d", *TransactionId, BarrierPosition);
	UE_LOGF(LogLoreAssetsTracker, Verbose, "(%ls) Queue Length: %d, Undo Count:%d, CurrentUndoBarrier at: %d, BarrierPosition: %d", *TransactionId, GEditor->Trans->GetQueueLength(), GEditor->Trans->GetUndoCount(), GEditor->Trans->GetCurrentUndoBarrier(), BarrierPosition);

	int32 UndoCount = 0;
	while ((GEditor->Trans->GetQueueLength() > 0) && (BarrierPosition > -1) &&
		   (GEditor->Trans->GetQueueLength() - GEditor->Trans->GetUndoCount() >= BarrierPosition))
	{
		if (GEditor->Trans->GetQueueLength() - GEditor->Trans->GetUndoCount() == BarrierPosition)
		{
			UE_LOGF(LogLoreAssetsTracker, VeryVerbose, "(%ls) Removing Undo barrier at current undo position (CurrentUndoBarrier at: %d, BarrierPosition: %d)", *TransactionId, GEditor->Trans->GetCurrentUndoBarrier(), BarrierPosition);
			GEditor->Trans->RemoveUndoBarrier();
		}

		if (GEditor->Trans->GetCurrentUndoBarrier() > BarrierPosition)
		{
			UE_LOGF(LogLoreAssetsTracker, VeryVerbose, "(%ls) Removing Undo barrier belonging to a different checkout along the way (CurrentUndoBarrier at: %d, BarrierPosition: %d)", *TransactionId, GEditor->Trans->GetCurrentUndoBarrier(), BarrierPosition);
			GEditor->Trans->RemoveUndoBarrier();
		}

		FText UndoError;
		if (GEditor->Trans->CanUndo(&UndoError))
		{
			UndoCount++;
			GEditor->Trans->Undo(false);
			UE_LOGF(LogLoreAssetsTracker, VeryVerbose, "(%ls) Undo applied: Queue Length: %d, Undo Count:%d, BarrierPosition: %d", *TransactionId, GEditor->Trans->GetQueueLength(), GEditor->Trans->GetUndoCount(), BarrierPosition);
		}
		else
		{
			UE_LOGF(LogLoreAssetsTracker, VeryVerbose, "(%ls) Cannot Undo: %ls", *TransactionId, *(UndoError.ToString()));

			if (UndoError.ToString().Contains(TEXT("in progress")))
			{
				break;
			}
		}
	}

	UE_LOGF(LogLoreAssetsTracker, Verbose, "(%ls) UNDO FINISHED, Undid %d operation(s)", *TransactionId, UndoCount);

	return (UndoCount > 0);
}

void FLoreAssetsTracker::UndoBarrier(const FString& TransactionId, int32 BarrierPosition)
{
	while (GEditor->Trans->GetCurrentUndoBarrier() >= BarrierPosition)
	{
		int32 PreviousUndoBarrier = GEditor->Trans->GetCurrentUndoBarrier();

		GEditor->Trans->RemoveUndoBarrier();

		UE_LOGF(LogLoreAssetsTracker, Verbose, "(%ls) UNDO BARRIER REMOVED: Queue Length: %d, Undo Count:%d, CurrentUndoBarrier at: %d", *TransactionId, GEditor->Trans->GetQueueLength(), GEditor->Trans->GetUndoCount(), GEditor->Trans->GetCurrentUndoBarrier());

		if (GEditor->Trans->GetCurrentUndoBarrier() == PreviousUndoBarrier)
		{
			return;
		}
	}
}

void FLoreAssetsTracker::UndoWarning(const TArray<FString>& Files, FSourceControlOperationRef& CheckOutOperation)
{
	ISourceControlProvider& SourceControlProvider = ISourceControlModule::Get().GetProvider();

	EConflictWarningWidgetMode::Type ErrorType = EConflictWarningWidgetMode::CONFLICT_UNDEFINED;
	if (CheckOutOperation->GetResultInfo().Tags.Num() > 0)
	{
		// Checkouts that fail for a well-known reason are tagged with the error code,
		// see FLoreAssetsTracker::OnPostUnsavedAssetAutoCheckoutFailure()

		FString ErrorTag = CheckOutOperation->GetResultInfo().Tags[0];
		if (ErrorTag.Equals(TEXT("ECheckoutState::NotCurrent")))
		{
			ErrorType = EConflictWarningWidgetMode::CONFLICT_UNDONE_NOTCURRENT;
		}
		if (ErrorTag.Equals(TEXT("ECheckoutState::LockedByOther")))
		{
			ErrorType = EConflictWarningWidgetMode::CONFLICT_UNDONE_LOCKEDBYOTHER;
		}
	}

	TArray<FSourceControlStateRef> Items;
	Items.Reserve(Files.Num());

	FText ToastMessage = LOCTEXT("Conflicted_Warning_Generic", "Check Out Failed. See Output Log for additional information.");
	if (ErrorType == EConflictWarningWidgetMode::CONFLICT_UNDONE_NOTCURRENT)
	{
		for (const FString& Filename : Files)
		{
			FSourceControlStatePtr State = SourceControlProvider.GetState(Filename, EStateCacheUsage::Use);
			if (State.IsValid() && !State->IsCurrent())
			{
				Items.Add(State.ToSharedRef());
			}
		}

		if (Items.Num() == 1)
		{
			const FText& AssetName = LoreSourceControlUtils::GetAssetDisplayName(Items[0]->GetFilename());
			ToastMessage = FText::Format(LOCTEXT("Conflicted_Not_Latest_Single", "Cannot edit '{0}' that has a newer version available - sync latest, and try again"), AssetName);
		}
		else
		{
			ToastMessage = FText::Format(LOCTEXT("Conflicted_Not_Latest", "Cannot edit {0} assets that have a newer version available - sync latest, and try again"), FText::AsNumber(Items.Num()));
		}
	}
	if (ErrorType == EConflictWarningWidgetMode::CONFLICT_UNDONE_LOCKEDBYOTHER)
	{
		for (const FString& Filename : Files)
		{
			FSourceControlStatePtr State = SourceControlProvider.GetState(Filename, EStateCacheUsage::Use);
			if (State.IsValid() && State->IsCheckedOutOther())
			{
				Items.Add(State.ToSharedRef());
			}
		}

		if (Items.Num() == 1)
		{
			FString LockedByUser;
			Items[0]->IsCheckedOutOther(&LockedByUser);

			const FText& AssetName = LoreSourceControlUtils::GetAssetDisplayName(Items[0]->GetFilename());
			const FText& UserName = FText::FromString(LockedByUser);
			ToastMessage = FText::Format(LOCTEXT("Conflicted_Locked_Single", "Cannot edit '{0}' checked out by {1}"), AssetName, UserName);
		}
		else
		{
			ToastMessage = FText::Format(LOCTEXT("Conflicted_Locked", "Cannot edit {0} assets checked out by others"), FText::AsNumber(Items.Num()));
		}
	}
	ShowWarningNotification(ToastMessage);

	if (ErrorType == EConflictWarningWidgetMode::CONFLICT_UNDONE_NOTCURRENT && bShowChangesUndoneNotCurrentWindow)
	{
		const bool bHideMessage = ShowChangesUndoneWindow(Items, ErrorType);
		bShowChangesUndoneNotCurrentWindow = !bHideMessage;
	}
	if (ErrorType == EConflictWarningWidgetMode::CONFLICT_UNDONE_LOCKEDBYOTHER && bShowChangesUndoneLockedByOtherWindow)
	{
		const bool bHideMessage = ShowChangesUndoneWindow(Items, ErrorType);
		bShowChangesUndoneLockedByOtherWindow = !bHideMessage;
	}
}

void FLoreAssetsTracker::OnUndo(const FTransactionContext& TransactionContext, bool Succeeded)
{
	if (!Succeeded)
	{
		return;
	}

	const bool bEnabled = IsEnabled();
	if (!bEnabled)
	{
		return;
	}

	// Get transaction and validate it's a succeeded checkout in order to release files that got back to unmodified state
	FString TransactionId = TransactionContext.TransactionId.ToString();
	FTransactionData* TransactionData = FindTransactionData(TransactionId);
	if (!TransactionData)
	{
		return;
	}
	// No need to release if no checkout is related to this transaction
	if (!TransactionData->bCheckout)
	{
		return;
	}
	// If it has failed checkouts, no need to release anything as it was automatically rolled back
	if (TransactionData->Failure.Num() > 0)
	{
		return;
	}


	// Gather all files touched by the operations related to the transaction
	TSet<FString> NonDirtyFiles;
	for (const FSourceControlOperationRef& Operation : TransactionData->Success)
	{
		// Consider only assets that are going back to non-dirty state
		for (const FString& FilePath : Operations[Operation].Files)
		{
			FString PackageName;
			if (FPackageName::TryConvertFilenameToLongPackageName(FilePath, PackageName))
			{
				UPackage* Package = FindPackage(nullptr, *PackageName);
				if (Package && !Package->IsDirty())
				{
					NonDirtyFiles.Add(FilePath);
				}
			}
		}
	}

	if (NonDirtyFiles.Num() > 0)
	{
		TArray<FString> FilesToRelease;
		ISourceControlModule& SourceControlModule = ISourceControlModule::Get();
		ISourceControlProvider& LoreSourceControlProvider = SourceControlModule.GetProvider();

		// Check against current version to see if the files got back to original state
		for (const FString& FilePath : NonDirtyFiles)
		{
			FSourceControlStatePtr State = LoreSourceControlProvider.GetState(FilePath, EStateCacheUsage::Use);
			if (State.IsValid() && State->IsCheckedOut() && !State->IsModified())
			{
				FilesToRelease.Add(FilePath);
			}
		}
		// Release lock on files that got back to unmodified versioned state
		if (FilesToRelease.Num() > 0)
		{
			FSourceControlOperationRef UnlockOperation = ISourceControlOperation::Create<FLoreUnlock>();
			LoreSourceControlProvider.Execute(UnlockOperation, FilesToRelease, EConcurrency::Asynchronous);
		}
	}
}

void FLoreAssetsTracker::OnRedo(const FTransactionContext& TransactionContext, bool Succeeded)
{
	// TODO: Track redos to reacquire locks if needed
}

void FLoreAssetsTracker::ShowWarningNotification(const FText& Msg)
{
	// Setup the notification for operation feedback
	FNotificationInfo Info(Msg);
	Info.ExpireDuration = 5.0f;
	Info.bFireAndForget = true;
	Info.Image = FAppStyle::GetBrush("Icons.WarningWithColor");
	TSharedPtr<SNotificationItem> Notification = FSlateNotificationManager::Get().AddNotification(Info);
}

bool FLoreAssetsTracker::ShowChangesUndoneWindow(const TArray<FSourceControlStateRef>& Items, const EConflictWarningWidgetMode::Type& ConflictType)
{
	TArray<FString> Filenames;
	Filenames.Reserve(Items.Num());

	for (const FSourceControlStateRef& Item : Items)
	{
		Filenames.Add(Item->GetFilename());
	}

	FText Message;
	if (ConflictType == EConflictWarningWidgetMode::CONFLICT_UNDONE_NOTCURRENT)
	{
		Message = LOCTEXT("UndoneNotCurrentConflictText", "You cannot edit the following assets because the project is not synced to the latest revision.\r\n\r\n"
			"Your changes will be automatically rolled back. If you need to change these assets, sync the latest revision first.\r\n\r\n"
			"<RichTextBlock.BoldHighlight>Tip</>: To avoid this issue in the future, always sync to the latest version and check in changes regularly.");
	}
	if (ConflictType == EConflictWarningWidgetMode::CONFLICT_UNDONE_LOCKEDBYOTHER)
	{
		Message = LOCTEXT("UndoneLockedByOtherConflictText", "You cannot edit the following assets because they are checked out by another user.\r\n\r\n"
			"Your changes will be automatically rolled back. If you need to change these assets, coordinate with your teammate to check them back in.");
	}

	FSourceControlWindows::FCheckedOutSetupInfo SetupInfo;
	SetupInfo.TitleText = LOCTEXT("WarningTitleChangesUndone", "Assets Not Available for Edit");
	SetupInfo.MessageText = Message;
	SetupInfo.CloseText = LOCTEXT("CloseButton", "Close");
	SetupInfo.CheckboxText = LOCTEXT("SuppressCheckBox", "Don't show this again");
	SetupInfo.bShowColumnAssetName = true;
	SetupInfo.bShowColumnAssetClass = true;
	SetupInfo.bShowColumnUserName = (ConflictType == EConflictWarningWidgetMode::CONFLICT_UNDONE_LOCKEDBYOTHER);
	
	return FSourceControlWindows::PromptForCheckedOut(/*bUseSourceControlStateCache=*/true, Filenames, SetupInfo);
}

void FLoreAssetsTracker::ShowChangesWhileOfflineWindow()
{
	bShownChangesWhileOfflineDialog = true; // Only show dialog once per offline period.

	if (LoreSourceControlUtils::CanPromptUser())
	{
		FText OfflineTitle = NSLOCTEXT("FileHelper", "OfflineDialogTitle", "Warning: Changes While Offline");
		FText OfflineMessage = NSLOCTEXT("FileHelper", "OfflineDialogMessage",
			"Changes you make while offline may conflict with your teammates' work when you reconnect.\r\n\r\n"
			"To minimize conflicts, reconnect as soon as possible.");

		FSuppressableWarningDialog::FSetupInfo Info(OfflineMessage, OfflineTitle, TEXT("ShowOfflineModeWarning"), GEditorPerProjectIni);
		Info.ConfirmText = NSLOCTEXT("FileHelper", "OfflineDialog_ConfirmText", "Ok");
		Info.CheckBoxText = NSLOCTEXT("FileHelper", "OfflineDialog_CheckBoxText", "Don't show this again");
		Info.bDefaultToSuppressInTheFuture = true;

		FSuppressableWarningDialog OfflineModeWarningDialog(Info);
		OfflineModeWarningDialog.ShowModal();
	}
	else
	{
		UE_LOGF(LogLoreAssetsTracker, Warning, "Changes made while offline may conflict with others' work on reconnect.");
	}
}

void FLoreAssetsTracker::ShowChangesWhileRewoundWindow()
{
	bShownChangesWhileRewoundDialog = true; // Only show dialog once per rewound period.

	if (LoreSourceControlUtils::CanPromptUser())
	{
		FText RewoundTitle = NSLOCTEXT("FileHelper", "RewoundDialogTitle", "Warning: Changes to Rewound Revision");
		FText RewoundMessage = NSLOCTEXT("FileHelper", "RewoundDialogMessage",
			"Changes you make while synced to an older revision may conflict with changes made in later revisions, if you choose to bring your changes forward the next time you sync latest.\r\n\r\n"
			"To minimize conflicts, sync to the latest revision before you make changes.");

		FSuppressableWarningDialog::FSetupInfo Info(RewoundMessage, RewoundTitle, TEXT("ShowRewoundModeWarning"), GEditorPerProjectIni);
		Info.ConfirmText = NSLOCTEXT("FileHelper", "RewoundDialog_ConfirmText", "Ok");
		Info.CheckBoxText = NSLOCTEXT("FileHelper", "RewoundDialog_CheckBoxText", "Don't show this again");
		Info.bDefaultToSuppressInTheFuture = false;

		FSuppressableWarningDialog RewoundModeWarningDialog(Info);
		RewoundModeWarningDialog.ShowModal();
	}
	else
	{
		UE_LOGF(LogLoreAssetsTracker, Warning, "Changes made while rewound to an older revision may conflict with later revisions.");
	}
}

void FLoreAssetsTracker::RecordUndoEvent(bool bSucceeded) const
{
	if (FEngineAnalytics::IsAvailable())
	{
		FEngineAnalytics::GetProvider().RecordEvent(
			TEXT("Editor.Usage.SourceControl.AutoUndo"),
			TEXT("Success"),
			bSucceeded ? TEXT("True") : TEXT("False")
		);
	}
}

FLoreAssetsTracker::FTransactionData* FLoreAssetsTracker::FindTransactionData(const FString& TransactionId)
{
	FTransactionData* TransactionData = Transactions.FindByPredicate(
		[TransactionId](const FTransactionData& TransactionData)
		{
			return TransactionData.TransactionId == TransactionId;
		}
	);

	return TransactionData;
}

#undef LOCTEXT_NAMESPACE