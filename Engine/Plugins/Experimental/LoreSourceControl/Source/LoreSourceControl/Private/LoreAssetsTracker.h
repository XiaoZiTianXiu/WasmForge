// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Templates/SharedPointer.h"
#include "ISourceControlProvider.h"
#include "Misc/ITransaction.h"

class ISourceControlState;
class UPackage;
class UWorld;

namespace EConflictWarningWidgetMode
{
	enum Type
	{
		CONFLICT_UNDEFINED,				// Uninitialized
		CONFLICT_UNDONE_NOTCURRENT,		// Conflict on change because it's not at latest which caused the change to be undone
		CONFLICT_UNDONE_LOCKEDBYOTHER	// Conflict on change because it's locked by someone else which caused the change to be undone
	};
}

/**
 * Tracks exclusive checkout and release for assets
 */
class FLoreAssetsTracker : public TSharedFromThis<FLoreAssetsTracker>
{
public:
	FLoreAssetsTracker();
	virtual ~FLoreAssetsTracker();

	void SetAutoUndoOnFailedCheckout(bool InAutoUndoOnFailedCheckout);
	bool GetAutoUndoOnFailedCheckout() { return bAutoUndoOnFailedCheckout; }

	void Tick();

private:
	bool IsEnabled() const;
	bool IsRewound(const FString& InPath = TEXT("")) const;

	void OnUnsavedAssetAdded(const FString& FileAbsPathname);
	void OnPreUnsavedAssetAutoCheckout(const FString& FileAbsPathname, FSourceControlOperationRef& CheckOutOperation);
	void OnPostUnsavedAssetAutoCheckoutSuccess(const FString& FileAbsPathname, FSourceControlOperationRef const& CheckOutOperation);
	void OnPostUnsavedAssetAutoCheckoutFailure(const FString& FileAbsPathname, FSourceControlOperationRef const& CheckOutOperation);
	void OnPostUnsavedAssetAutoCheckoutCancel(const FString& FileAbsPathname, FSourceControlOperationRef const& CheckOutOperation);

	/** Invoked when the undo stack changes. */
	void OnUndo(const FTransactionContext& TransactionContext, bool Succeeded);
	void OnRedo(const FTransactionContext& TransactionContext, bool Succeeded);
	void OnUndoBufferChanged();
	void OnTransactionStateChanged(const FTransactionContext& InTransactionContext, const ETransactionStateEventType InTransactionState);

	bool UndoOperation(const FString& TransactionId, int32 BarrierPosition);
	void UndoBarrier(const FString& TransactionId, int32 BarrierPosition);
	void UndoWarning(const TArray<FString>& Files, FSourceControlOperationRef& CheckOutOperation);

	/** Show a toast notification. */
	void ShowWarningNotification(const FText& Msg);

	/** Show the window which explains to the user why their changes were undone. */
	/** Returns whether the user has the 'Hide Message' box checked in the dialog. */
	bool ShowChangesUndoneWindow(const TArray<FSourceControlStateRef>& Items, const EConflictWarningWidgetMode::Type& ConflictType);

	/** Show the window which explains to the user why it's unwise to make modifications when offline. */
	void ShowChangesWhileOfflineWindow();

	/** Show the window which explains to the user why it's unwise to make modifications while rewound. */
	void ShowChangesWhileRewoundWindow();

	/** Record the AutoUndo event. */
	void RecordUndoEvent(bool bSucceeded) const;

private:
	/** CheckOut operation data */
	struct FOperationData
	{
		FString TransactionId;
		int32 RefCount = 0;

		TArray<FString> Files;
	};

	/* Transaction data */
	struct FTransactionData
	{
		FString TransactionId;
		int32 BarrierPosition = -1;
		bool bFinished = false;		// Is the transaction finished?
		bool bCanceled = false;		// Is the transaction started?
		bool bCheckout = false;		// Is the transaction associated with any checkout operations?

		TSet<FSourceControlOperationRef> Pending;
		TSet<FSourceControlOperationRef> Success;
		TSet<FSourceControlOperationRef> Failure;
		TSet<FSourceControlOperationRef> Cancel;
	};

private:
	/** Finds transaction data by its id */
	FTransactionData* FindTransactionData(const FString& TransactionId);

private:
	/** Ordered array of transaction data */
	TArray<FTransactionData> Transactions;

	/** Maps an operation to its data */
	TMap<FSourceControlOperationRef, FOperationData> Operations;

	/** Set of all transactions in the Undo buffer */
	TSet<FString> UndoStackTransactions;

	/** Whether to automatically undo operations on assets that cannot be checked out */
	bool bAutoUndoOnFailedCheckout = true;

	/** Whether to show a window explaining to the user why their changes were undone */
	bool bShowChangesUndoneNotCurrentWindow = true;
	bool bShowChangesUndoneLockedByOtherWindow = true;

	/** Whether the user made changes while offline */
	bool bMadeChangesWhileOffline = false;
	bool bShownChangesWhileOfflineDialog = false;

	/** Whether the user made changes while rewound */
	bool bMadeChangesWhileRewound = false;
	bool bShownChangesWhileRewoundDialog = false;

	/** Number of transactions busy */
	int32 NumTransactionsBusy = 0;
};