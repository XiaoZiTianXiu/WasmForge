// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Rigs/RigHierarchyDefines.h"
#include "UObject/Object.h"
#include "ModularRigArrayConnectorBlankRowStore.generated.h"

/** Blank (unset, UI-only) display indices for one array connector. */
USTRUCT()
struct FModularRigArrayConnectorBlankRows
{
	GENERATED_BODY()

	UPROPERTY()
	TArray<int32> DisplayIndices;
};

/**
 * Transactional store of the blank (unset) rows an array connector shows.
 *
 * The hierarchy model never stores None targets, so a row the user has added but not yet resolved
 * has no model entry. Those rows are held here instead, keyed by connector, addressed by display
 * index. 
 */
UCLASS(Transient)
class UModularRigArrayConnectorBlankRowStore
	: public UObject
{
	GENERATED_BODY()

public:

	/** Broadcast whenever a connector's blank rows changed, so every view showing them can refresh. */
	FSimpleMulticastDelegate& OnBlankRowsChanged() { return BlankRowsChangedDelegate; }
	/** Returns how many blank rows this connector currently holds. */
	int32 GetBlankRowCount(const FRigElementKey& InConnectorKey) const;

	/** Whether the row at this display index is blank rather than a resolved target. */
	bool IsBlankRow(const FRigElementKey& InConnectorKey, int32 InDisplayIndex) const;

	/**
	 * Returns the target array index for a display row, the count of resolved rows before it.
	 * Serves as a resolved row's edit index or a blank row's insertion index.
	 */
	int32 GetTargetIndexForRow(const FRigElementKey& InConnectorKey, int32 InDisplayIndex) const;

	/** Returns this connector's blank display indices, or empty if it has none. */
	TArray<int32> GetBlankRowIndices(const FRigElementKey& InConnectorKey) const;

	/** Adds a blank row after every existing row of this connector. Pass the connector's resolved-target count. */
	void AppendBlankRow(const FRigElementKey& InConnectorKey, int32 InResolvedTargetCount);

	/** Inserts a blank row at InDisplayIndex, shifting the rows at or after it down by one. */
	void InsertBlankRow(const FRigElementKey& InConnectorKey, int32 InDisplayIndex);

	/** Drops the blank at InDisplayIndex after it resolved to a target in place, so no rows shift. */
	void ForgetBlankRow(const FRigElementKey& InConnectorKey, int32 InDisplayIndex);

	/** Marks InDisplayIndex blank after its target was cleared in place, so no rows shift. */
	void MarkBlankRow(const FRigElementKey& InConnectorKey, int32 InDisplayIndex);

	/** Drops every blank row for this connector. */
	void ForgetAllBlankRows(const FRigElementKey& InConnectorKey);

	/** Replaces this connector's blank indices wholesale, dropping the entry when the new set is empty. */
	void SetBlankRowIndices(const FRigElementKey& InConnectorKey, const TArray<int32>& InDisplayIndices);

	/** Updates the blank indices for a row inserted at InDisplayIndex, shifting those at or after it down by one. */
	void UpdateForInsertedRow(const FRigElementKey& InConnectorKey, int32 InDisplayIndex);

	/** Updates the blank indices for a row removed at InDisplayIndex, dropping a blank there and shifting those above up by one. */
	void UpdateForRemovedRow(const FRigElementKey& InConnectorKey, int32 InDisplayIndex);

#if WITH_EDITOR
	// UObject interface
	virtual void PostTransacted(const FTransactionObjectEvent& TransactionEvent) override;
#endif

private:
	/** Shifts the blank indices at or after InDisplayIndex down by one, without notifying. */
	void ShiftBlankRowsForInsertedRow(const FRigElementKey& InConnectorKey, int32 InDisplayIndex);

	/** Blank display indices for each array connector. */
	UPROPERTY()
	TMap<FRigElementKey, FModularRigArrayConnectorBlankRows> BlankArrayConnectorRows;

	FSimpleMulticastDelegate BlankRowsChangedDelegate;
};
