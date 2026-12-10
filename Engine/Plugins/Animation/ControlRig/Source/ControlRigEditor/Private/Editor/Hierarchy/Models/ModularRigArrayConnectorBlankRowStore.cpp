// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Editor/Hierarchy/Models/ModularRigArrayConnectorBlankRowStore.h"
#include "Misc/TransactionObjectEvent.h"

int32 UModularRigArrayConnectorBlankRowStore::GetBlankRowCount(const FRigElementKey& InConnectorKey) const
{
	const FModularRigArrayConnectorBlankRows* BlankRows = BlankArrayConnectorRows.Find(InConnectorKey);
	return BlankRows ? BlankRows->DisplayIndices.Num() : 0;
}

bool UModularRigArrayConnectorBlankRowStore::IsBlankRow(const FRigElementKey& InConnectorKey, int32 InDisplayIndex) const
{
	const FModularRigArrayConnectorBlankRows* BlankRows = BlankArrayConnectorRows.Find(InConnectorKey);
	return BlankRows && BlankRows->DisplayIndices.Contains(InDisplayIndex);
}

int32 UModularRigArrayConnectorBlankRowStore::GetTargetIndexForRow(const FRigElementKey& InConnectorKey, int32 InDisplayIndex) const
{
	// The committed-target index is the count of resolved rows before this row, i.e. the display index minus
	// the blank (unset) rows that precede it.
	int32 BlankRowsBefore = 0;
	if (const FModularRigArrayConnectorBlankRows* BlankRows = BlankArrayConnectorRows.Find(InConnectorKey))
	{
		for (const int32 BlankDisplayIndex : BlankRows->DisplayIndices)
		{
			if (BlankDisplayIndex < InDisplayIndex)
			{
				++BlankRowsBefore;
			}
		}
	}

	return InDisplayIndex - BlankRowsBefore;
}

TArray<int32> UModularRigArrayConnectorBlankRowStore::GetBlankRowIndices(const FRigElementKey& InConnectorKey) const
{
	const FModularRigArrayConnectorBlankRows* BlankRows = BlankArrayConnectorRows.Find(InConnectorKey);
	return BlankRows ? BlankRows->DisplayIndices : TArray<int32>();
}

void UModularRigArrayConnectorBlankRowStore::AppendBlankRow(const FRigElementKey& InConnectorKey, int32 InResolvedTargetCount)
{
	Modify();

	// The Add button appends a new blank row.
	TArray<int32>& DisplayIndices = BlankArrayConnectorRows.FindOrAdd(InConnectorKey).DisplayIndices;
	DisplayIndices.Add(InResolvedTargetCount + DisplayIndices.Num());

	BlankRowsChangedDelegate.Broadcast();
}

void UModularRigArrayConnectorBlankRowStore::InsertBlankRow(const FRigElementKey& InConnectorKey, int32 InDisplayIndex)
{
	Modify();
	ShiftBlankRowsForInsertedRow(InConnectorKey, InDisplayIndex);
	BlankArrayConnectorRows.FindOrAdd(InConnectorKey).DisplayIndices.Add(InDisplayIndex);

	BlankRowsChangedDelegate.Broadcast();
}

void UModularRigArrayConnectorBlankRowStore::ForgetBlankRow(const FRigElementKey& InConnectorKey, int32 InDisplayIndex)
{
	Modify();

	if (FModularRigArrayConnectorBlankRows* BlankRows = BlankArrayConnectorRows.Find(InConnectorKey))
	{
		BlankRows->DisplayIndices.Remove(InDisplayIndex);
		if (BlankRows->DisplayIndices.IsEmpty())
		{
			BlankArrayConnectorRows.Remove(InConnectorKey);
		}
	}

	BlankRowsChangedDelegate.Broadcast();
}

void UModularRigArrayConnectorBlankRowStore::MarkBlankRow(const FRigElementKey& InConnectorKey, int32 InDisplayIndex)
{
	Modify();
	BlankArrayConnectorRows.FindOrAdd(InConnectorKey).DisplayIndices.AddUnique(InDisplayIndex);

	BlankRowsChangedDelegate.Broadcast();
}

void UModularRigArrayConnectorBlankRowStore::ForgetAllBlankRows(const FRigElementKey& InConnectorKey)
{
	Modify();
	BlankArrayConnectorRows.Remove(InConnectorKey);

	BlankRowsChangedDelegate.Broadcast();
}

void UModularRigArrayConnectorBlankRowStore::SetBlankRowIndices(const FRigElementKey& InConnectorKey, const TArray<int32>& InDisplayIndices)
{
	Modify();
	if (InDisplayIndices.IsEmpty())
	{
		BlankArrayConnectorRows.Remove(InConnectorKey);
	}
	else
	{
		BlankArrayConnectorRows.FindOrAdd(InConnectorKey).DisplayIndices = InDisplayIndices;
	}

	BlankRowsChangedDelegate.Broadcast();
}

void UModularRigArrayConnectorBlankRowStore::UpdateForInsertedRow(const FRigElementKey& InConnectorKey, int32 InDisplayIndex)
{
	Modify();
	ShiftBlankRowsForInsertedRow(InConnectorKey, InDisplayIndex);

	BlankRowsChangedDelegate.Broadcast();
}

void UModularRigArrayConnectorBlankRowStore::UpdateForRemovedRow(const FRigElementKey& InConnectorKey, int32 InDisplayIndex)
{
	Modify();
	FModularRigArrayConnectorBlankRows* BlankRows = BlankArrayConnectorRows.Find(InConnectorKey);
	if (!BlankRows)
	{
		return;
	}

	// A blank at this index (if any) is gone. Every blank above it slides up one.
	BlankRows->DisplayIndices.Remove(InDisplayIndex);
	for (int32& BlankDisplayIndex : BlankRows->DisplayIndices)
	{
		if (BlankDisplayIndex > InDisplayIndex)
		{
			--BlankDisplayIndex;
		}
	}

	if (BlankRows->DisplayIndices.IsEmpty())
	{
		BlankArrayConnectorRows.Remove(InConnectorKey);
	}

	BlankRowsChangedDelegate.Broadcast();
}

void UModularRigArrayConnectorBlankRowStore::ShiftBlankRowsForInsertedRow(const FRigElementKey& InConnectorKey, int32 InDisplayIndex)
{
	if (FModularRigArrayConnectorBlankRows* BlankRows = BlankArrayConnectorRows.Find(InConnectorKey))
	{
		for (int32& BlankDisplayIndex : BlankRows->DisplayIndices)
		{
			if (BlankDisplayIndex >= InDisplayIndex)
			{
				++BlankDisplayIndex;
			}
		}
	}
}

#if WITH_EDITOR
void UModularRigArrayConnectorBlankRowStore::PostTransacted(const FTransactionObjectEvent& TransactionEvent)
{
	Super::PostTransacted(TransactionEvent);

	if (TransactionEvent.GetEventType() == ETransactionObjectEventType::UndoRedo)
	{
		BlankRowsChangedDelegate.Broadcast();
	}
}
#endif
