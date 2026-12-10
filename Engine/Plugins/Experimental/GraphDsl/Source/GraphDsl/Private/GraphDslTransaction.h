// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "UObject/ObjectKey.h"

class UObject;

namespace UE::GraphDsl
{
	class IGraphDslDomain;

	/** Editor transaction with explicit commit or rollback. Rollback ends the transaction and then
	 * undoes its record because cancellation does not restore object state. A unique context prevents
	 * undoing another transaction. The object does nothing when no editor is available. */
	class FGraphDslTransactionScope
	{
	public:
		FGraphDslTransactionScope(const FString& Context, const FText& Description);
		~FGraphDslTransactionScope();

		FGraphDslTransactionScope(const FGraphDslTransactionScope&) = delete;
		FGraphDslTransactionScope& operator=(const FGraphDslTransactionScope&) = delete;

		// True when a transaction was opened.
		bool IsOpen() const { return TransactionId != INDEX_NONE; }

		// End the transaction and keep its effects.
		void Commit();

		/** Ends and undoes the transaction. Returns true after a successful rollback or when no
		 * transaction was open; false when the matching undo record could not be verified. */
		bool Abort();

	private:
		/** Ends the transaction and undoes it only when our record is still the newest. Our record
		 *  missing entirely means it changed nothing and was discarded, which is not a failure. */
		bool EndAndUndo();

		FString Context;
		int32 TransactionId = INDEX_NONE;
		bool bFinished = false;
	};

	/** Balances BeginMutation and EndMutation once for the outermost guard on an asset. Successful
	 * finalization occurs inside the transaction; failure finalization occurs after rollback so
	 * notifications observe restored state. Non-transactional work in EndMutation(true) cannot be
	 * undone if the subsequent canonical readback fails. */
	class FGraphDslMutationGuard
	{
	public:
		FGraphDslMutationGuard(IGraphDslDomain& InDomain, UObject* InAsset, const FString& InScope);
		~FGraphDslMutationGuard();

		FGraphDslMutationGuard(const FGraphDslMutationGuard&) = delete;
		FGraphDslMutationGuard& operator=(const FGraphDslMutationGuard&) = delete;

		// Complete the outermost mutation once; later calls are ignored.
		void Complete(bool bSuccess);

	private:
		IGraphDslDomain& Domain;
		UObject* Asset = nullptr;
		FString Scope;
		FObjectKey AssetKey;
		bool bIsOutermost = false;
		bool bCompleted = false;

		// End the outermost mutation and decrement its nesting depth.
		void EndMutation(bool bSuccess);

		// The guard that changes the depth from zero to one owns BeginMutation and EndMutation.
		static TMap<FObjectKey, int32>& DepthMap();
	};
}
