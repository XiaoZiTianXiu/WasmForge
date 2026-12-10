// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "GraphDsl/GraphDslDomain.h"
#include "Templates/Casts.h"
#include "UObject/ObjectKey.h"
#include "UObject/WeakObjectPtr.h"

/** Shared domain plumbing for mutation state, warning buffers, change tracking, and conservative
 * incremental-operation helpers. */
namespace UE::GraphDsl
{
	/** TScratch must contain TArray<FString> Warnings. BeginMutation replaces stale scratch;
	 * TakeMutationWarnings drains it before EndMutation removes it, so OnEndMutation cannot warn. */
	template <typename TAsset, typename TScratch>
	class TGraphDslDomainBase : public IGraphDslDomain
	{
	public:
		virtual void BeginMutation(UObject* Asset, const FString& Scope) override
		{
			if (Asset == nullptr)
			{
				return;
			}
			MutationScratch.Add(FObjectKey(Asset), TScratch());
			OnBeginMutation(AsAsset(Asset), Scope);
		}

		virtual void EndMutation(UObject* Asset, const FString& Scope, bool bSuccess) override
		{
			if (Asset == nullptr)
			{
				return;
			}
			TScratch Scratch;
			const bool bHadScratch = MutationScratch.RemoveAndCopyValue(FObjectKey(Asset), Scratch);
			OnEndMutation(AsAsset(Asset), Scope, bSuccess, bHadScratch ? &Scratch : nullptr);
		}

		virtual void TakeMutationWarnings(UObject* Asset, TArray<FString>& OutWarnings) override
		{
			if (TScratch* Scratch = Asset ? MutationScratch.Find(FObjectKey(Asset)) : nullptr)
			{
				OutWarnings.Append(Scratch->Warnings);
				Scratch->Warnings.Reset();
			}
		}

	protected:
		// Casts the generic interface asset to this domain's asset type.
		TAsset* AsAsset(UObject* Asset) const
		{
			return Cast<TAsset>(Asset);
		}

		// Returns the current mutation scratch, creating it when absent.
		TScratch& ScratchFor(const UObject* Asset)
		{
			return MutationScratch.FindOrAdd(FObjectKey(Asset));
		}

		// Returns the stored mutation scratch, or null when absent.
		TScratch* FindScratch(const UObject* Asset)
		{
			return MutationScratch.Find(FObjectKey(Asset));
		}

		// Adds a warning to be drained after a successful incremental mutation.
		void AddOpWarning(const UObject* Asset, FString Warning)
		{
			ScratchFor(Asset).Warnings.Add(MoveTemp(Warning));
		}

		// Optional typed hook called after fresh mutation scratch is installed.
		virtual void OnBeginMutation(TAsset* Asset, const FString& Scope)
		{
		}

		// Scratch is the removed mutation state, or null when BeginMutation did not run.
		virtual void OnEndMutation(TAsset* Asset, const FString& Scope, bool bSuccess, TScratch* Scratch)
		{
		}

	private:
		TMap<FObjectKey, TScratch> MutationScratch;
	};

	/**
	 * Lazily subscribes to object changes and assigns monotonic counters. Each newly tracked object
	 * receives a fresh value so a reloaded object does not accidentally match a stale session.
	 */
	template <typename TWatched, typename THandles>
	class TGraphDslChangeTracker
	{
	public:
		// Installs the callbacks represented by THandles and returns their handles.
		TFunction<THandles(TWatched&)> Subscribe;

		// Removes callbacks previously returned by Subscribe.
		TFunction<void(TWatched&, const THandles&)> Unsubscribe;

		// Starts tracking Watched if necessary and returns its current change counter.
		uint64 CounterFor(TWatched* Watched)
		{
			if (Watched == nullptr)
			{
				return 0;
			}
			EnsureSubscribed(Watched);
			const uint64* Counter = Counters.Find(FObjectKey(Watched));
			return Counter != nullptr ? *Counter : 0;
		}

		// No-op for untracked objects.
		void Bump(const UObject* Watched)
		{
			if (uint64* Counter = Watched ? Counters.Find(FObjectKey(Watched)) : nullptr)
			{
				*Counter = NextSerial();
			}
		}

		// True when no objects are currently tracked.
		bool IsEmpty() const
		{
			return Counters.IsEmpty();
		}

		// Required before the owning module unloads.
		void UnsubscribeAll()
		{
			for (const TPair<FObjectKey, TWeakObjectPtr<TWatched>>& Pair : Subscribed)
			{
				if (TWatched* Watched = Pair.Value.GetEvenIfUnreachable())
				{
					Unsubscribe(*Watched, Subscriptions.FindChecked(Pair.Key));
				}
			}
			Subscribed.Reset();
			Subscriptions.Reset();
			Counters.Reset();
		}

	private:
		void EnsureSubscribed(TWatched* Watched)
		{
			const FObjectKey Key(Watched);
			if (Subscriptions.Contains(Key))
			{
				return;
			}
			for (auto It = Subscribed.CreateIterator(); It; ++It)
			{
				if (!It->Value.IsValid())
				{
					if (TWatched* Stale = It->Value.GetEvenIfUnreachable())
					{
						Unsubscribe(*Stale, Subscriptions.FindChecked(It->Key));
					}
					Subscriptions.Remove(It->Key);
					Counters.Remove(It->Key);
					It.RemoveCurrent();
				}
			}
			Counters.Add(Key, NextSerial());
			Subscriptions.Add(Key, Subscribe(*Watched));
			Subscribed.Add(Key, Watched);
		}

		static uint64 NextSerial()
		{
			static uint64 Serial = 0;
			return ++Serial;
		}

		TMap<FObjectKey, uint64> Counters;
		TMap<FObjectKey, THandles> Subscriptions;
		TMap<FObjectKey, TWeakObjectPtr<TWatched>> Subscribed;
	};
}

namespace UE::GraphDsl::Granular
{
	// Whether an unresolved baseline ID requests a rebuild or reports a stale session.
	enum class EUnresolvedIdPolicy : uint8
	{
		Escalate,
		FailStale,
	};

	// FailStale fills the canonical stale-session error.
	inline EGraphDslOpResult UnresolvedId(EUnresolvedIdPolicy Policy, const FString& NodeId, FGraphDslError& OutError)
	{
		if (Policy == EUnresolvedIdPolicy::Escalate)
		{
			return EGraphDslOpResult::NotImplemented;
		}
		OutError = FGraphDslError::Make(ErrorCodes::UnknownNodeId, EGraphDslErrorKind::ApplyFailed,
			FString::Printf(TEXT("no node with id '%s' (the session baseline may be stale)"), *NodeId));
		return EGraphDslOpResult::Failed;
	}

	/**
	 * Requests a rebuild when a write fails or changes observable shape. The rebuild replaces any
	 * partial mutation in the same transaction. Supply an explicit comparator when operator== folds
	 * case.
	 */
	template <typename FShape, typename FEquals>
	EGraphDslOpResult WriteCheckingShape(TFunctionRef<FShape()> Snapshot, FEquals&& Equal, TFunctionRef<bool()> Write)
	{
		const FShape Before = Snapshot();
		if (!Write())
		{
			return EGraphDslOpResult::NotImplemented;
		}
		return Equal(Snapshot(), Before) ? EGraphDslOpResult::Succeeded : EGraphDslOpResult::NotImplemented;
	}

	template <typename FShape>
	EGraphDslOpResult WriteCheckingShape(TFunctionRef<FShape()> Snapshot, TFunctionRef<bool()> Write)
	{
		return WriteCheckingShape<FShape>(Snapshot,
			[](const FShape& A, const FShape& B) { return A == B; }, Write);
	}

	/**
	 * Runs an undo action unless dismissed. Use it when an operation creates temporary state that an
	 * entry rebuild may not discover if the operation later returns NotImplemented.
	 */
	class FScopedOpCleanup
	{
	public:
		explicit FScopedOpCleanup(TFunction<void()> InUndo)
			: Undo(MoveTemp(InUndo))
		{
		}

		~FScopedOpCleanup()
		{
			if (!bDismissed && Undo)
			{
				Undo();
			}
		}

		// Keeps the created state by disabling the undo action.
		void Dismiss()
		{
			bDismissed = true;
		}

		FScopedOpCleanup(const FScopedOpCleanup&) = delete;
		FScopedOpCleanup& operator=(const FScopedOpCleanup&) = delete;

	private:
		TFunction<void()> Undo;
		bool bDismissed = false;
	};
}
