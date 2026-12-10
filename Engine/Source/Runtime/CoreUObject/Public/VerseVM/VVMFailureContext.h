// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#if WITH_VERSE_VM || defined(__INTELLISENSE__)

#include "Misc/ReverseIterate.h"

#include "VerseVM/VVMCell.h"
#include "VerseVM/VVMFrame.h"
#include "VerseVM/VVMGlobalTrivialEmergentTypePtr.h"
#include "VerseVM/VVMRef.h"
#include "VerseVM/VVMRestValue.h"
#include "VerseVM/VVMTask.h"
#include "VerseVM/VVMTransaction.h"
#include "VerseVM/VVMTree.h"
#include "VerseVM/VVMType.h"
#include "VerseVM/VVMWriteBarrier.h"

namespace Verse
{
struct FOp;

struct AUTORTFM_DISABLE VFailureContext : VCell
	, TIntrusiveTree<VFailureContext>
{
	DECLARE_DERIVED_VCPPCLASSINFO(COREUOBJECT_API, VCell);
	COREUOBJECT_API static TGlobalTrivialEmergentTypePtr<&StaticCppClassInfo> GlobalTrivialEmergentType;

	// TODO: We could organize this class to point to a "Rare Data" cell
	// that has fields that are populated just when leniency is encountered.

	// Base TIntrusiveTree is used to track children FailureContexts. The Next/Prev pointers
	// will only be populated if we encounter leniency, since they represent sibling
	// failure contexts. We only remove children from the parent tree after they're
	// done executing. A failure context is done executing when we run the EndFailureContext
	// opcode with no suspensions left, or when all suspensions created inside of it are
	// finished executing, or if failure is encountered.

	// Used to restore state when failure is encountered in *this* failure context.
	TWriteBarrier<VTask> Task;
	TWriteBarrier<VFrame> Frame;
	TWriteBarrier<VValue> IncomingEffectToken; // Used to restore the effect token when failure is encountered. Used both during lenient and non-lenient execution.
	TWriteBarrier<VBatchedRefs> BatchedRefs;
	FOp* FailurePC;

	// These fields are used during lenient execution.
	VRestValue BeforeThenEffectToken{0};
	VRestValue DoneEffectToken{0};
	FOp* ThenPC{nullptr};
	FOp* DonePC{nullptr};

	uint32 SuspensionCount{0};
	bool bFailed{false};
	bool bExecutedEndFailureContextOpcode{false};
	FTrail Trail;
	FTransaction Transaction;

	static VFailureContext& New(
		FAllocationContext Context,
		VTask* Task,
		VFailureContext* Parent,
		VFrame& Frame,
		VValue IncomingEffectToken,
		VBatchedRefs* BatchedRefs,
		FOp* FailurePC)
	{
		return *new (Context.AllocateFastCell(sizeof(VFailureContext))) VFailureContext(
			Context,
			Task,
			Parent,
			Frame,
			IncomingEffectToken,
			BatchedRefs,
			FailurePC);
	}

	void FinishedExecuting(FAllocationContext Context)
	{
		Detach(Context);
	}

	template <FTransaction::EAbortMode AbortMode = FTransaction::EAbortMode::Default>
	void Fail(FAccessContext Context)
	{
		// Failure contexts form a tree, but only a single path can have active transactions.
		// For example, in this Verse code:
		// if (<ParentTransaction>):
		//     if (<Child1>): ...
		//     if (<Child2>): ...
		// Child2 can only start after Child1 commits or aborts.
		//
		// Transactions and trails should both be rolled back child-to-parent.
		ForEachInPostOrder([Context](VFailureContext& FailureContext) {
			if (FailureContext.Transaction.IsActive())
			{
				FailureContext.Transaction.Abort<AbortMode>(Context);
			}
			FailureContext.Trail.Log.Backtrack(Context);
			FailureContext.Trail.Log.Empty();
			FailureContext.bFailed = true;
		});
	}

	// Visit each element of the subtree rooted at `this` in postorder.
	// Children are visited before parents, and siblings from right to left.
	template <typename FunctionType>
	void ForEachInPostOrder(FunctionType&& Function)
	{
		// Fast path for leaf failure contexts. Also simplifies the slow path below in several ways.
		if (LIKELY(!LastChild.Get()))
		{
			Function(*this);
			return;
		}

		VFailureContext* FailureContext = this;
		while (true)
		{
			// Walk down the right edge of the tree until we find a leaf.
			while (FailureContext->LastChild)
			{
				FailureContext = FailureContext->LastChild.Get();
			}

			while (true)
			{
				Function(*FailureContext);

				if (FailureContext == this)
				{
					return;
				}

				// Walk across siblings until we find the left edge.
				if (FailureContext->Prev)
				{
					FailureContext = FailureContext->Prev.Get();
					break;
				}

				// Walk up the left edge of the tree until we find a left sibling.
				FailureContext = FailureContext->Parent.Get();
			}
		}
	}

	VFailureContext(
		FAllocationContext Context,
		VTask* Task,
		VFailureContext* Parent,
		VFrame& Frame,
		VValue IncomingEffectToken,
		VBatchedRefs* BatchedRefs,
		FOp* FailurePC)
		: VCell(Context, &GlobalTrivialEmergentType.Get(Context))
		, TIntrusiveTree(Context, Parent)
		, Task(Context, Task)
		, Frame(Context, Frame)
		, IncomingEffectToken(Context, IncomingEffectToken)
		, BatchedRefs(Context, BatchedRefs)
		, FailurePC(FailurePC)
		, Trail(Parent ? &Parent->Trail : nullptr)
	{
	}
};

} // namespace Verse

#endif
