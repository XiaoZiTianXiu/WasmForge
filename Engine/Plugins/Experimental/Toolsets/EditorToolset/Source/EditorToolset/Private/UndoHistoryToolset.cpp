// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UndoHistoryToolset.h"

#include "Algo/LevenshteinDistance.h"
#include "Editor.h"
#include "Editor/Transactor.h"
#include "Kismet/KismetSystemLibrary.h"
#include "Misc/Guid.h"
#include "Misc/ITransaction.h"
#include "Misc/TransactionObjectEvent.h"
#include "Templates/SharedPointer.h"
#include "UObject/Object.h"
#include "UObject/SoftObjectPath.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(UndoHistoryToolset)

namespace UE::ToolsetRegistry::Private
{

/**
 * Returns the editor's transaction buffer, or raises a script error and returns null when there
 * is no editor transactor (e.g. running without an editor). Callers should return early on null.
 */
const UTransactor* GetTransactor()
{
	if (!GEditor || !GEditor->Trans)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("No editor transaction buffer is available."));
		return nullptr;
	}
	return GEditor->Trans;
}

/**
 * Reads the objects a transaction modified and the properties that changed on each, matching the
 * Undo History panel's transaction details view. Fills at most MaxObjects entries and returns the
 * total number of objects the transaction modified (which may exceed the number filled).
 */
int32 FillModifiedObjects(const FTransaction& Transaction, int32 MaxObjects, TArray<FUndoHistoryModifiedObject>& OutModifiedObjects)
{
	const FTransactionDiff Diff = Transaction.GetHistoricDiff();
	const int32 TotalObjects = Diff.DiffMap.Num();

	OutModifiedObjects.Reserve(FMath::Clamp(MaxObjects, 0, TotalObjects));
	for (const TPair<FName, TSharedPtr<FTransactionObjectEvent>>& Pair : Diff.DiffMap)
	{
		if (OutModifiedObjects.Num() >= MaxObjects)
		{
			break;
		}

		const TSharedPtr<FTransactionObjectEvent>& Event = Pair.Value;
		if (!Event.IsValid())
		{
			continue;
		}

		FUndoHistoryModifiedObject& Modified = OutModifiedObjects.AddDefaulted_GetRef();
		Modified.Object = FSoftObjectPath(Event->GetOriginalObjectPathName().ToString());
		Modified.ObjectClass = FSoftClassPath(Event->GetOriginalObjectClassPathName().ToString());
		Modified.ChangedProperties.Reserve(Event->GetChangedProperties().Num());
		for (const FName PropertyName : Event->GetChangedProperties())
		{
			Modified.ChangedProperties.Add(PropertyName.ToString());
		}

		Modified.bHasNameChange = Event->HasNameChange();
		Modified.bHasOuterChange = Event->HasOuterChange();
		Modified.bHasExternalPackageChange = Event->HasExternalPackageChange();
		Modified.bHasPendingKillChange = Event->HasPendingKillChange();
		// Pass InSerializationOnly=true so this reflects only the raw non-property-changes flag,
		// not id/pending-kill changes (which are surfaced by their own flags above).
		Modified.bHasNonPropertyChanges = Event->HasNonPropertyChanges(/*InSerializationOnly=*/true);
	}

	return TotalObjects;
}

} // namespace UE::ToolsetRegistry::Private

TArray<FUndoHistoryTransaction> UUndoHistoryToolset::GetRecentTransactions(int32 Count, int32 Offset)
{
	using namespace UE::ToolsetRegistry;

	TArray<FUndoHistoryTransaction> Result;

	const UTransactor* Transactor = Private::GetTransactor();
	if (!Transactor)
	{
		return Result;
	}

	if (Count <= 0 || Offset < 0)
	{
		UKismetSystemLibrary::RaiseScriptError(
			TEXT("Count must be positive and Offset must not be negative."));
		return Result;
	}

	// The queue is oldest-first, so the newest transaction is at the highest index. Walk backwards
	// from the newest (skipping Offset of them) and collect up to Count entries.
	const int32 QueueLength = Transactor->GetQueueLength();
	const int32 StartIndex = QueueLength - 1 - Offset;

	Result.Reserve(FMath::Clamp(StartIndex + 1, 0, Count));
	for (int32 QueueIndex = StartIndex; QueueIndex >= 0 && Result.Num() < Count; --QueueIndex)
	{
		const FTransaction* Transaction = Transactor->GetTransaction(QueueIndex);
		if (!Transaction)
		{
			continue;
		}

		FUndoHistoryTransaction& Entry = Result.AddDefaulted_GetRef();
		Entry.Label = Transaction->GetTitle().ToString();
		Entry.TransactionId = Transaction->GetId();
	}

	return Result;
}

TArray<FUndoHistoryTransactionMatch> UUndoHistoryToolset::SearchTransactions(const FString& Query, int32 Count, int32 Offset)
{
	using namespace UE::ToolsetRegistry;

	TArray<FUndoHistoryTransactionMatch> Matches;

	const UTransactor* Transactor = Private::GetTransactor();
	if (!Transactor)
	{
		return Matches;
	}

	if (Count <= 0 || Offset < 0)
	{
		UKismetSystemLibrary::RaiseScriptError(
			TEXT("Count must be positive and Offset must not be negative."));
		return Matches;
	}

	const FString QueryLower = Query.ToLower();

	// Score every transaction by edit distance from its (lowercased) label.
	const int32 QueueLength = Transactor->GetQueueLength();
	Matches.Reserve(QueueLength);
	for (int32 QueueIndex = 0; QueueIndex < QueueLength; ++QueueIndex)
	{
		const FTransaction* Transaction = Transactor->GetTransaction(QueueIndex);
		if (!Transaction)
		{
			continue;
		}

		FUndoHistoryTransactionMatch& Entry = Matches.AddDefaulted_GetRef();
		Entry.Label = Transaction->GetTitle().ToString();
		Entry.TransactionId = Transaction->GetId();
		// Count newest-first (0 = most recent) to match GetRecentTransactions and GetTransactionRecencyIndex.
		Entry.RecencyIndex = QueueLength - 1 - QueueIndex;
		Entry.EditDistance = Algo::LevenshteinDistance(QueryLower, Entry.Label.ToLower());
	}

	if (Query.IsEmpty())
	{
		// No label to match against: order purely by recency (a lower recency index is newer).
		Matches.Sort([](const FUndoHistoryTransactionMatch& A, const FUndoHistoryTransactionMatch& B)
			{
				return A.RecencyIndex < B.RecencyIndex;
			});
	}
	else
	{
		// Closest label match first (smaller edit distance); break ties toward the more recent
		// transaction (a lower recency index is newer).
		Matches.Sort([](const FUndoHistoryTransactionMatch& A, const FUndoHistoryTransactionMatch& B)
			{
				if (A.EditDistance != B.EditDistance)
				{
					return A.EditDistance < B.EditDistance;
				}
				return A.RecencyIndex < B.RecencyIndex;
			});
	}

	// Trim the ranked array in place to the requested [Offset, Offset + Count) window and return it,
	// avoiding a second array and per-element copies. Keep slack rather than reallocating to shrink.
	if (Offset > 0)
	{
		Matches.RemoveAt(0, FMath::Min(Offset, Matches.Num()), EAllowShrinking::No);
	}
	if (Matches.Num() > Count)
	{
		Matches.SetNum(Count, EAllowShrinking::No);
	}

	return Matches;
}

int32 UUndoHistoryToolset::GetTransactionRecencyIndex(const FGuid& TransactionId)
{
	using namespace UE::ToolsetRegistry;

	const UTransactor* Transactor = Private::GetTransactor();
	if (!Transactor)
	{
		return INDEX_NONE;
	}

	const int32 QueueIndex = Transactor->FindTransactionIndex(TransactionId);
	if (QueueIndex == INDEX_NONE)
	{
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(
			TEXT("No transaction with id '%s' is in the undo buffer."), *TransactionId.ToString()));
		return INDEX_NONE;
	}

	// Count newest-first so the result matches GetRecentTransactions' ordering and Offset: index 0
	// is the most recent transaction.
	return Transactor->GetQueueLength() - 1 - QueueIndex;
}

FUndoHistoryTransactionDetails UUndoHistoryToolset::GetTransactionDetails(const FGuid& TransactionId, int32 MaxObjects)
{
	using namespace UE::ToolsetRegistry;

	FUndoHistoryTransactionDetails Result;

	const UTransactor* Transactor = Private::GetTransactor();
	if (!Transactor)
	{
		return Result;
	}

	const int32 QueueIndex = Transactor->FindTransactionIndex(TransactionId);
	if (QueueIndex == INDEX_NONE)
	{
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(
			TEXT("No transaction with id '%s' is in the undo buffer."), *TransactionId.ToString()));
		return Result;
	}

	const FTransaction* Transaction = Transactor->GetTransaction(QueueIndex);
	if (!Transaction)
	{
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(
			TEXT("Transaction with id '%s' could not be read from the undo buffer."), *TransactionId.ToString()));
		return Result;
	}

	const FTransactionContext TransactionContext = Transaction->GetContext();
	Result.Label = TransactionContext.Title.ToString();
	Result.Context = TransactionContext.Context;
	if (const UObject* PrimaryObject = TransactionContext.PrimaryObject)
	{
		Result.PrimaryObject = FSoftObjectPath(PrimaryObject);
	}

	// Transactions at or past the current undo position have been undone and are pending redo.
	Result.bIsUndone = QueueIndex >= (Transactor->GetQueueLength() - Transactor->GetUndoCount());

	Result.TotalModifiedObjects = Private::FillModifiedObjects(*Transaction, MaxObjects, Result.ModifiedObjects);

	return Result;
}

bool UUndoHistoryToolset::IsToolsetHidden_Implementation(const TScriptInterface<IToolsetPermissionProvider>& Provider) const
{
	return Provider->IsRestricted();
}
