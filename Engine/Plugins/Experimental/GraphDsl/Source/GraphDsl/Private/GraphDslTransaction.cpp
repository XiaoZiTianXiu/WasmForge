// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "GraphDslTransaction.h"

#include "Editor.h"
#include "Editor/EditorEngine.h"
#include "Editor/Transactor.h"
#include "GraphDsl/GraphDslDomain.h"
#include "Misc/ITransaction.h"

DEFINE_LOG_CATEGORY_STATIC(LogGraphDslTransaction, Log, All);

namespace UE::GraphDsl
{
	FGraphDslTransactionScope::FGraphDslTransactionScope(const FString& InContext, const FText& Description)
		: Context(InContext)
	{
		if (GEditor != nullptr)
		{
			TransactionId = GEditor->BeginTransaction(*Context, Description, nullptr);
		}
	}

	FGraphDslTransactionScope::~FGraphDslTransactionScope()
	{
		// Roll back if the service exits without explicitly finishing.
		if (!bFinished)
		{
			Abort();
		}
	}

	void FGraphDslTransactionScope::Commit()
	{
		if (bFinished || TransactionId == INDEX_NONE || GEditor == nullptr)
		{
			bFinished = true;
			return;
		}
		GEditor->EndTransaction();
		bFinished = true;
	}

	bool FGraphDslTransactionScope::Abort()
	{
		if (bFinished || TransactionId == INDEX_NONE || GEditor == nullptr)
		{
			bFinished = true;
			return true;
		}
		const bool bUndone = EndAndUndo();
		bFinished = true;
		return bUndone;
	}

	bool FGraphDslTransactionScope::EndAndUndo()
	{
		// End before undoing; cancellation would not restore object state.
		GEditor->EndTransaction();

		UTransactor* Transactor = GEditor->Trans;
		if (Transactor == nullptr)
		{
			return false;
		}

		/** Ending an empty transaction discards its record. Find this transaction by context first,
		 * then undo it only if it is still the newest record. */
		const int32 QueueLength = Transactor->GetQueueLength();
		int32 FoundIndex = INDEX_NONE;
		for (int32 Index = QueueLength - 1; Index >= 0; --Index)
		{
			const FTransaction* Candidate = Transactor->GetTransaction(Index);
			if (Candidate != nullptr && Candidate->GetContext().Context == Context)
			{
				FoundIndex = Index;
				break;
			}
		}

		if (FoundIndex == INDEX_NONE)
		{
			return true;
		}

		const int32 NewestIndex = QueueLength - Transactor->GetUndoCount() - 1;
		if (FoundIndex != NewestIndex)
		{
			UE_LOGF(LogGraphDslTransaction, Warning,
				"Cannot roll back '%ls': it is no longer the newest undo record. Its effects remain.",
				*Context);
			return false;
		}

		// The caller receives the failure; suppress the misleading editor undo notification.
		const bool bPreviousSquelch = GEditor->bSquelchTransactionNotification;
		GEditor->bSquelchTransactionNotification = true;
		GEditor->UndoTransaction(/*bCanRedo=*/false);
		GEditor->bSquelchTransactionNotification = bPreviousSquelch;
		return true;
	}

	TMap<FObjectKey, int32>& FGraphDslMutationGuard::DepthMap()
	{
		static TMap<FObjectKey, int32> Map;
		return Map;
	}

	FGraphDslMutationGuard::FGraphDslMutationGuard(IGraphDslDomain& InDomain, UObject* InAsset, const FString& InScope)
		: Domain(InDomain)
		, Asset(InAsset)
		, Scope(InScope)
		, AssetKey(InAsset)
	{
		check(IsInGameThread());

		int32& Depth = DepthMap().FindOrAdd(AssetKey);
		bIsOutermost = (Depth == 0);
		++Depth;

		if (bIsOutermost)
		{
			Domain.BeginMutation(Asset, Scope);
		}
	}

	FGraphDslMutationGuard::~FGraphDslMutationGuard()
	{
		check(IsInGameThread());

		// Backstop: if the service never called Complete (early return or throw), end as a failure.
		if (!bCompleted)
		{
			EndMutation(false);
		}
	}

	void FGraphDslMutationGuard::Complete(bool bSuccess)
	{
		if (bCompleted)
		{
			return;
		}
		EndMutation(bSuccess);
	}

	void FGraphDslMutationGuard::EndMutation(bool bSuccess)
	{
		bCompleted = true;

		int32* Depth = DepthMap().Find(AssetKey);
		if (ensure(Depth != nullptr))
		{
			--(*Depth);
			if (*Depth <= 0)
			{
				DepthMap().Remove(AssetKey);
			}
		}

		if (bIsOutermost)
		{
			Domain.EndMutation(Asset, Scope, bSuccess);
		}
	}
}
