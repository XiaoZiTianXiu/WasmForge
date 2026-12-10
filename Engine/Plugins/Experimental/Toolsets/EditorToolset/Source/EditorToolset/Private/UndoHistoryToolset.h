// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "Containers/UnrealString.h"
#include "Misc/Guid.h"
#include "UObject/SoftObjectPath.h"

#include "ToolsetRegistry/ToolsetDefinition.h"

#include "UndoHistoryToolset.generated.h"

/**
 * A single transaction in the editor's undo history.
 */
USTRUCT(BlueprintType)
struct FUndoHistoryTransaction
{
	GENERATED_USTRUCT_BODY()

public:
	/** Human-readable label for the transaction, as shown in the editor's Undo History panel. */
	UPROPERTY(BlueprintReadOnly, Category = "UndoHistory")
	FString Label;

	/** Unique id of the transaction. */
	UPROPERTY(BlueprintReadOnly, Category = "UndoHistory")
	FGuid TransactionId;
};

/**
 * A transaction returned by SearchTransactions, with its fuzzy-match score against the query.
 */
USTRUCT(BlueprintType)
struct FUndoHistoryTransactionMatch
{
	GENERATED_USTRUCT_BODY()

public:
	/** Human-readable label for the transaction, as shown in the editor's Undo History panel. */
	UPROPERTY(BlueprintReadOnly, Category = "UndoHistory")
	FString Label;

	/** Unique id of the transaction. */
	UPROPERTY(BlueprintReadOnly, Category = "UndoHistory")
	FGuid TransactionId;

	/** Levenshtein edit distance between the query and the label, both lowercased. Lower is a closer
	 *  match; 0 means they are equal. */
	UPROPERTY(BlueprintReadOnly, Category = "UndoHistory")
	int32 EditDistance = 0;

	/** How far back the transaction is in the undo history, counted newest-first: 0 is the most
	 *  recent transaction, 1 the next, and so on. */
	UPROPERTY(BlueprintReadOnly, Category = "UndoHistory")
	int32 RecencyIndex = 0;
};

/**
 * One object modified by a transaction, with the properties that changed on it.
 */
USTRUCT(BlueprintType)
struct FUndoHistoryModifiedObject
{
	GENERATED_USTRUCT_BODY()

public:
	/** The modified object. */
	UPROPERTY(BlueprintReadOnly, Category = "UndoHistory")
	FSoftObjectPath Object;

	/** Class of the modified object. */
	UPROPERTY(BlueprintReadOnly, Category = "UndoHistory")
	FSoftClassPath ObjectClass;

	/** Names of the properties that changed on this object. May be empty when the change was
	 *  not a simple property edit (e.g. object created or deleted). */
	UPROPERTY(BlueprintReadOnly, Category = "UndoHistory")
	TArray<FString> ChangedProperties;

	/** True if the object's name changed. */
	UPROPERTY(BlueprintReadOnly, Category = "UndoHistory")
	bool bHasNameChange = false;

	/** True if the object's outer changed. */
	UPROPERTY(BlueprintReadOnly, Category = "UndoHistory")
	bool bHasOuterChange = false;

	/** True if the object's assigned (external) package changed. */
	UPROPERTY(BlueprintReadOnly, Category = "UndoHistory")
	bool bHasExternalPackageChange = false;

	/** True if the object's pending-kill state changed, i.e. it was created or destroyed. */
	UPROPERTY(BlueprintReadOnly, Category = "UndoHistory")
	bool bHasPendingKillChange = false;

	/** True if the object changed in ways beyond its properties (e.g. from custom serialization). */
	UPROPERTY(BlueprintReadOnly, Category = "UndoHistory")
	bool bHasNonPropertyChanges = false;
};

/**
 * Detailed information about a single transaction in the undo history.
 */
USTRUCT(BlueprintType)
struct FUndoHistoryTransactionDetails
{
	GENERATED_USTRUCT_BODY()

public:
	/** Human-readable label for the transaction, as shown in the Undo History panel. */
	UPROPERTY(BlueprintReadOnly, Category = "UndoHistory")
	FString Label;

	/** The system that created the transaction (e.g. the tool or editor), when recorded. */
	UPROPERTY(BlueprintReadOnly, Category = "UndoHistory")
	FString Context;

	/** The key object the transaction edited (e.g. the edited blueprint). Unset when the transaction
	 *  did not record a primary object. */
	UPROPERTY(BlueprintReadOnly, Category = "UndoHistory")
	FSoftObjectPath PrimaryObject;

	/** True when the transaction has already been undone and would be re-applied by the next redo. */
	UPROPERTY(BlueprintReadOnly, Category = "UndoHistory")
	bool bIsUndone = false;

	/** Total number of objects the transaction modified. May exceed the number of entries in
	 *  ModifiedObjects when that list was truncated. */
	UPROPERTY(BlueprintReadOnly, Category = "UndoHistory")
	int32 TotalModifiedObjects = 0;

	/** The objects the transaction modified and which properties changed on each. May be truncated;
	 *  TotalModifiedObjects holds the full count. */
	UPROPERTY(BlueprintReadOnly, Category = "UndoHistory")
	TArray<FUndoHistoryModifiedObject> ModifiedObjects;
};

/**
 * Tools for inspecting the Unreal Editor's undo history (the same queue shown in the Undo History
 * panel). Use these to see what recently changed and exactly which objects and properties each edit
 * touched, e.g. to ground "what did my last edits do?" questions.
 */
UCLASS(BlueprintType, Hidden, MinimalAPI)
class UUndoHistoryToolset : public UToolsetDefinition
{
	GENERATED_BODY()

public:
	/**
	 * Returns transactions from the undo history, newest first.
	 * @param Count Maximum number of transactions to return; must be positive.
	 * @param Offset Number of newest transactions to skip before collecting, for paging back
	 *   through the history; must not be negative. 0 starts at the most recent.
	 * @return Up to Count transactions, newest first.
	 */
	UFUNCTION(meta = (AICallable), Category = "UndoHistory")
	static TArray<FUndoHistoryTransaction> GetRecentTransactions(int32 Count = 15, int32 Offset = 0);

	/**
	 * Searches the undo history by transaction label using a fuzzy (edit-distance) match, closest
	 * match first. When two transactions match a query equally well the more recent one is returned
	 * first.
	 * @param Query Text to match against transaction labels. Case-insensitive. An empty query
	 *   returns the most recent transactions.
	 * @param Count Maximum number of matches to return; must be positive.
	 * @param Offset Number of top-ranked matches to skip before collecting, for paging through
	 *   results; must not be negative. 0 starts at the closest match.
	 * @return Up to Count matching transactions, closest match first, ties broken by recency.
	 */
	UFUNCTION(meta = (AICallable), Category = "UndoHistory")
	static TArray<FUndoHistoryTransactionMatch> SearchTransactions(const FString& Query, int32 Count = 15, int32 Offset = 0);

	/**
	 * Returns how far back a transaction is in the undo history, counted newest-first: 0 is the most
	 * recent transaction, 1 the next, and so on.
	 * @param TransactionId The id of the transaction.
	 * @return The newest-first index, or INDEX_NONE (-1) when no transaction with that id is in the
	 *   undo buffer.
	 */
	UFUNCTION(meta = (AICallable), Category = "UndoHistory")
	static int32 GetTransactionRecencyIndex(const FGuid& TransactionId);

	/**
	 * Returns detailed information about a single transaction
	 * @param TransactionId The id of the transaction.
	 * @param MaxObjects Maximum number of modified objects to include in ModifiedObjects, to keep the
	 *   response compact for transactions that touch many objects (e.g. bulk deletes). Pass a larger
	 *   value to see more, or 0 to fetch only the count.
	 * @return Details for that transaction.
	 */
	UFUNCTION(meta = (AICallable), Category = "UndoHistory")
	static FUndoHistoryTransactionDetails GetTransactionDetails(const FGuid& TransactionId, int32 MaxObjects = 25);

	//~ Begin UToolsetDefinition Interface
	virtual bool IsToolsetHidden_Implementation(const TScriptInterface<IToolsetPermissionProvider>& Provider) const override;
	//~ End UToolsetDefinition Interface
};
