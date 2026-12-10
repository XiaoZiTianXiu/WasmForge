// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#if WITH_VERSE_VM || defined(__INTELLISENSE__)
#include "VerseVM/VVMContextImpl.h"
#include "AutoRTFM.h"
#include "Experimental/Async/MultiUniqueLock.h"
#include "Misc/StringBuilder.h"
#include "VerseVM/VVMBytecode.h"
#include "VerseVM/VVMBytecodesAndCaptures.h"
#include "VerseVM/VVMConservativeStackEntryFrame.h"
#include "VerseVM/VVMConservativeStackExitFrame.h"
#include "VerseVM/VVMContext.h"
#include "VerseVM/VVMDebugger.h"
#include "VerseVM/VVMFailureContext.h"
#include "VerseVM/VVMFrame.h"
#include "VerseVM/VVMHardHandshakeContext.h"
#include "VerseVM/VVMLog.h"
#include "VerseVM/VVMNativeProcedure.h"
#include "VerseVM/VVMNeverDestroyed.h"
#include "VerseVM/VVMRuntimeError.h"
#include "VerseVM/VVMSamplingProfiler.h"
#include "VerseVM/VVMSanitizers.h"
#include "VerseVM/VVMTask.h"
#include "VerseVM/VVMThreadLocalContextHolder.h"
#include "VerseVM/VVMTransaction.h"
#include "VerseVM/VVMTrue.h"
#include "VerseVM/VVMUniqueString.h"
#include "VerseVM/VVMVerseHangDetection.h"
#include "VerseVM/VVMWeakCellMap.h"
#include "verse_heap_ue.h"

namespace Verse
{
thread_local FThreadLocalContextHolder FContextImpl::CurrentThreadContext;
TNeverDestroyed<TSet<FContextImpl*>> FContextImpl::LiveContexts;
TNeverDestroyed<TArray<FContextImpl*>> FContextImpl::FreeContexts;
UE::FMutex FContextImpl::LiveAndFreeContextsMutex;
UE::FMutex FContextImpl::ContextCreationMutex;
UE::FMutex FContextImpl::StoppedWorldMutex;

FContextImpl* FContextImpl::GetCurrentImpl()
{
	return CurrentThreadContext.Get();
}

FORCENOINLINE void FContextImpl::EnterConservativeStack(TFunctionRef<void()> Func)
{
	check(!InConservativeStack());
	// Changes to conservative stack state can only happen when you have access, so that we don't race
	// with conservative marking, which only runs when you don't have access.
	check(HasAccess());
	FConservativeStackEntryFrame Frame;
	Frame.ExitFrame = TopExitFrame;
	TopEntryFrame = &Frame;
	Func();
	check(TopEntryFrame == &Frame);
	check(TopExitFrame == Frame.ExitFrame);
	TopEntryFrame = TopExitFrame ? TopExitFrame->EntryFrame : nullptr;
}

FORCENOINLINE void FContextImpl::ExitConservativeStack(TFunctionRef<void()> Func)
{
	check(TopEntryFrame);
	check(InConservativeStack());
	check(HasAccess());
	FConservativeStackExitFrameWithJmpBuf Frame;
#if PLATFORM_WINDOWS
#pragma warning(push)
#pragma warning(disable : 4611)
	setjmp(Frame.JmpBuf);
#pragma warning(pop)
#else
	_setjmp(Frame.JmpBuf);
#endif
	Frame.EntryFrame = TopEntryFrame;
	TopExitFrame = &Frame;
	Func();
	check(TopExitFrame == &Frame);
	check(TopEntryFrame == Frame.EntryFrame);
	TopExitFrame = TopEntryFrame->ExitFrame;
}

FContextImpl::FContextImpl()
{
	// This table is directly from pas_designated_intrinsic_heap.c. That's been optimized to death. Note that it allows some similar sizes to share the same
	// size class, which reduces fragmentation and improves allocator performance. It's a net space and time win.
	TArray<size_t> FastAllocatorSizes = {
		16,
		16,
		32,
		48,
		64,
		80,
		96,
		128,
		128,
		160,
		160,
		192,
		192,
		224,
		224,
		256,
		256,
		304,
		304,
		304,
		352,
		352,
		352,
		416,
		416,
		416,
		416};

	auto InitializeFastAllocators = [&FastAllocatorSizes](FastAllocatorArray& Allocators, FSubspace* Subspace) {
		V_DIE_UNLESS(FastAllocatorSizes.Num() == Allocators.size());

		size_t LastSizeByIndex = 0;
		size_t LastSizeByTable = 0;
		for (size_t Index = 0; Index < Allocators.size(); ++Index)
		{
			size_t SizeByIndex = Index << VERSE_HEAP_MIN_ALIGN_SHIFT;
			V_DIE_UNLESS(SizeByIndex <= FastAllocatorSizes[Index]);

			if (FastAllocatorSizes[Index] != LastSizeByTable)
			{
				// Make sure that the sizes aren't unnecessarily sloppy. In particular, an allocator at a particular index should only point
				// to a size that is larger than that index if there is also some larger index that matches that size exactly.
				check(LastSizeByIndex == LastSizeByTable);
			}

			LastSizeByIndex = SizeByIndex;
			LastSizeByTable = FastAllocatorSizes[Index];

			Allocators[Index].Initialize(Subspace, FastAllocatorSizes[Index]);
		}
	};

	InitializeFastAllocators(FastSpaceAllocators, FHeap::FastSpace);
	InitializeFastAllocators(AuxSpaceAllocators, FHeap::AuxSpace);
}

FContextImpl::~FContextImpl()
{
	V_DIE_IF_MSG(bGTrue, "Contexts should be pooled, never destroyed");
}

void FContextImpl::ValidateUnclaimedContext()
{
	V_DIE_IF(LifecycleState == EContextLifecycleState::LiveAndInUse);
	V_DIE_IF(bUsesManualStackScanning);
	V_DIE_IF(ManualStackScanRequested());
	V_DIE_IF(bIsInManuallyEmptyStack);
	ValidateContextHasEmptyStack();
}

void FContextImpl::ValidateContextHasEmptyStack()
{
	V_DIE_IF(HasAccess());
	V_DIE_IF(TopEntryFrame);
	V_DIE_IF(TopExitFrame);
	V_DIE_IF(State & HasAccessBit);
}

FContextImpl* FContextImpl::ClaimOrAllocateContext(EContextHeapRole HeapRole)
{
	using namespace UE;
	FContextImpl* Result;
	Result = CurrentThreadContext.Get();
	auto ApplyDebuggingBits = [](FContextImpl* Context) {
		if (GetDebugger() && GetDebugger()->HasConnectedClient())
		{
			Context->State |= HasDebuggerBit;
		}
	};

	if (Result)
	{
		TUniqueLock StateLock(Result->StateMutex);
		Result->ValidateUnclaimedContext();
		V_DIE_UNLESS(Result->LifecycleState == EContextLifecycleState::LiveButUnused);
		V_DIE_UNLESS(Result->HeapRole == HeapRole);
		Result->LifecycleState = EContextLifecycleState::LiveAndInUse;
		ApplyDebuggingBits(Result);
	}
	else
	{
		TUniqueLock StopTheWorldLock(StoppedWorldMutex);
		TUniqueLock CreationLock(ContextCreationMutex);
		TUniqueLock Lock(LiveAndFreeContextsMutex);
		if (FreeContexts->IsEmpty())
		{
			Result = new FContextImpl();
		}
		else
		{
			Result = FreeContexts->Pop();
		}
		Result->ValidateUnclaimedContext();
		{
			TUniqueLock StateLock(Result->StateMutex);
			V_DIE_UNLESS(Result->LifecycleState == EContextLifecycleState::Free);
			Result->LifecycleState = EContextLifecycleState::LiveAndInUse;
			Result->ThreadLocalCacheNode = verse_heap_get_thread_local_cache_node();
			Result->ThreadLocalCacheNodeVersion = pas_thread_local_cache_node_version(Result->ThreadLocalCacheNode);
			Result->HeapRole = HeapRole;
			ApplyDebuggingBits(Result);
		}
		LiveContexts->Add(Result);
		CurrentThreadContext.Set(Result);
	}
	return Result;
}

void FContextImpl::ReleaseContext()
{
	using namespace UE;
	TUniqueLock StateLock(StateMutex);
	V_DIE_UNLESS(LifecycleState == EContextLifecycleState::LiveAndInUse);
	V_DIE_UNLESS(CurrentThreadContext.Get() == this);
	if (ManualStackScanRequested())
	{
		ClearManualStackScanRequestWhileHoldingLock();
		V_DIE_IF(ManualStackScanRequested());
	}
	ValidateContextHasEmptyStack();
	LifecycleState = EContextLifecycleState::LiveButUnused;
	bUsesManualStackScanning = false;
	bIsInManuallyEmptyStack = false;
}

void FContextImpl::FreeContextDueToThreadDeath()
{
	using namespace UE;
	ValidateUnclaimedContext();
	TUniqueLock Lock(LiveAndFreeContextsMutex);
	{
		TUniqueLock StateLock(StateMutex);
		V_DIE_UNLESS(LifecycleState == EContextLifecycleState::LiveButUnused);
		// Must stop allocators before handshakes lose the ability to. Otherwise, we'll have some iteration
		// start while this thread still has allocators claiming some memory.
		StopAllocators();
		LifecycleState = EContextLifecycleState::Free;
		ThreadLocalCacheNode = nullptr;
		ThreadLocalCacheNodeVersion = 0;
		StopComputationWatchdog();
	}
	LiveContexts->Remove(this);
	FreeContexts->Push(this);
}

void FContextImpl::RequestHandshake(TUniqueFunction<void(FHandshakeContext)>&& HandshakeAction)
{
	using namespace UE;
	V_DIE_UNLESS(HandshakeMutex.IsLocked());
	TUniqueLock Lock(StateMutex);
	V_DIE_IF(State & HandshakeRequestedBit);
	State |= HandshakeRequestedBit;

	RequestedHandshakeAction = MoveTemp(HandshakeAction);

	// Now that we've set the HandshakeRequestedBit, the following could happen:
	// - If State = HasAccessBit | HandshakeRequestedBit, then the target thread might take a handshake slow
	//   path at any time, and then we will grab the StateMutex and execute the RequestedHandshakeAction.
	// - If State = HandshakeRequestedBit, then the target thread might not do anything for a while. Or, it might
	//   try to acquire access, in which case it'll execute the RequestedHandshakeAction.
}

bool FContextImpl::AttemptHandshakeAcknowledgement()
{
	using namespace UE;
	V_DIE_UNLESS(HandshakeMutex.IsLocked());
	TUniqueLock Lock(StateMutex);
	if (State & HandshakeRequestedBit)
	{
		// The handshake hasn't been acknowledged yet.
		if (State & HasAccessBit)
		{
			return false;
		}
		else
		{
			AcknowledgeHandshakeRequestWhileHoldingLock();
		}
	}
	V_DIE_IF(State & HandshakeRequestedBit);
	return true;
}

void FContextImpl::WaitForHandshakeAcknowledgement()
{
	using namespace UE;
	V_DIE_UNLESS(HandshakeMutex.IsLocked());
	TUniqueLock Lock(StateMutex);
	if (State & HandshakeRequestedBit)
	{
		// The handshake hasn't been acknowledged yet.
		if (State & HasAccessBit)
		{
			while (State & HandshakeRequestedBit)
			{
				StateConditionVariable.Wait(StateMutex);
			}
		}
		else
		{
			AcknowledgeHandshakeRequestWhileHoldingLock();
		}
	}
	V_DIE_IF(State & HandshakeRequestedBit);
}

void FContextImpl::AcknowledgeHandshakeRequest()
{
	using namespace UE;
	TUniqueLock Lock(StateMutex);
	AcknowledgeHandshakeRequestWhileHoldingLock();
}

void FContextImpl::AcknowledgeHandshakeRequestWhileHoldingLock()
{
	using namespace UE;
	V_DIE_UNLESS(StateMutex.IsLocked());
	if (State & HandshakeRequestedBit)
	{
		V_DIE_UNLESS(HandshakeMutex.IsLocked());
		TUniqueFunction<void(FHandshakeContext)> HandshakeAction = MoveTemp(RequestedHandshakeAction);
		V_DIE_UNLESS(HandshakeAction);
		V_DIE_IF(RequestedHandshakeAction);

		HandshakeAction(FHandshakeContext(this));

		// We must clear the handshake bit last. As soon as we clear the bit, the victim thread will think that
		// it's free to run!
		State &= ~HandshakeRequestedBit;
		StateConditionVariable.NotifyAll();
	}
}

void FContextImpl::SetIsInManuallyEmptyStack(bool bInIsInManuallyEmptyStack)
{
	using namespace UE;
	V_DIE_UNLESS(bUsesManualStackScanning);
	TUniqueLock Lock(StateMutex);
	V_DIE_IF(bManualStackScanRequested && bIsInManuallyEmptyStack);
	bIsInManuallyEmptyStack = bInIsInManuallyEmptyStack;
	if (bIsInManuallyEmptyStack && bManualStackScanRequested)
	{
		ClearManualStackScanRequestWhileHoldingLock();
	}
}

void FContextImpl::ClearManualStackScanRequest()
{
	using namespace UE;
	V_DIE_UNLESS(bUsesManualStackScanning);
	if (bManualStackScanRequested)
	{
		TUniqueLock Lock(StateMutex);
		ClearManualStackScanRequestWhileHoldingLock();
	}
}

void FContextImpl::ClearManualStackScanRequestWhileHoldingLock()
{
	using namespace UE;
	V_DIE_UNLESS(bUsesManualStackScanning);
	V_DIE_UNLESS(StateMutex.IsLocked());
	if (bManualStackScanRequested)
	{
		TUniqueLock Lock(FHeap::Mutex);
		V_DIE_UNLESS(FHeap::NumThreadsToScanStackManually);
		V_DIE_UNLESS(bManualStackScanRequested);

		// FIXME: Need a test for this. This is needed whenever a barrier runs.
		FHeap::MarkStack->Append(MoveTemp(MarkStack));

		FHeap::NumThreadsToScanStackManually--;
		bManualStackScanRequested = false;
		if (!FHeap::NumThreadsToScanStackManually)
		{
			FHeap::ConditionVariable.NotifyAll();
		}
	}
}

void FContextImpl::RequestStop()
{
	using namespace UE;
	TUniqueLock Lock(StateMutex);
	StopRequestCount++;
	State |= StopRequestedBit;
}

void FContextImpl::WaitForStop()
{
	using namespace UE;
	TUniqueLock Lock(StateMutex);
	V_DIE_UNLESS(State & StopRequestedBit);
	V_DIE_UNLESS(StopRequestCount);
	while (State & HasAccessBit)
	{
		StateConditionVariable.Wait(StateMutex);
	}
}

void FContextImpl::CancelStop()
{
	using namespace UE;
	TUniqueLock Lock(StateMutex);
	V_DIE_UNLESS(State & StopRequestedBit);
	V_DIE_UNLESS(StopRequestCount);
	StopRequestCount--;
	if (!StopRequestCount)
	{
		State &= ~StopRequestedBit;
	}
	StateConditionVariable.NotifyAll();
}

void FContextImpl::RequestRuntimeError()
{
	using namespace UE;
	TUniqueLock Lock(StateMutex);
	State |= RuntimeErrorRequestedBit;
}

void FContextImpl::ClearRuntimeErrorRequest()
{
	using namespace UE;
	TUniqueLock Lock(StateMutex);
	State &= ~RuntimeErrorRequestedBit;
}

void FContextImpl::PairHandshake(FContextImpl* TargetContext, TFunctionRef<void(FHandshakeContext)> HandshakeAction)
{
	using namespace UE;
	V_DIE_IF(State & HasAccessBit);
	TUniqueLock Lock(TargetContext->HandshakeMutex);
	TargetContext->RequestHandshake([HandshakeAction](FHandshakeContext Context) {
		HandshakeAction(Context);
	});
	TargetContext->WaitForHandshakeAcknowledgement();
}

void FContextImpl::SoftHandshake(TFunctionRef<void(FHandshakeContext)> HandshakeAction)
{
	using namespace UE;
	V_DIE_IF(State & HasAccessBit);
	TUniqueLock CreationLock(ContextCreationMutex);

	TSet<FContextImpl*> Contexts;
	{
		TUniqueLock Lock(LiveAndFreeContextsMutex);
		Contexts = *LiveContexts;
	}
	TArray<FMutex*> HandshakeMutexes;
	for (FContextImpl* Context : Contexts)
	{
		HandshakeMutexes.Push(&Context->HandshakeMutex);
	}

	TMultiUniqueLock<FMutex> HandshakeLock(MoveTemp(HandshakeMutexes));

	// Now we know that:
	// - No new thread can be created.
	// - `Contexts` has all the threads.
	// - No thread can do any kind of handshake but us.

	// This loop just requests handshakes from all threads. It's important that it only requests and doesn't
	// wait or do any work, because we urgently want to get to a state where all threads know that a handshake
	// has been requested.
	for (FContextImpl* Context : Contexts)
	{
		// It's weirdly OK for each of the contexts to get a function that closes over HandshakeAction, which
		// is on our stack. That's because we know that all of these threads will acknowledge our handshake
		// request - and call the function we've given them - before we pop this stack frame.
		Context->RequestHandshake([HandshakeAction](FHandshakeContext Context) {
			HandshakeAction(Context);
		});
	}

	// Now all threads know that a handshake has been requested. We could just wait for each thread in turn at
	// this point. But it's more scalable to first try to catch threads in a state where they have either
	// acknowledged the handshake, or we can acknowledge it on their behalf.
	TArray<FContextImpl*> ContextsToRemove;
	do
	{
		ContextsToRemove.Reset();
		for (FContextImpl* Context : Contexts)
		{
			if (Context->AttemptHandshakeAcknowledgement())
			{
				ContextsToRemove.Push(Context);
			}
		}
		for (FContextImpl* Context : ContextsToRemove)
		{
			Contexts.Remove(Context);
		}
	}
	while (!ContextsToRemove.IsEmpty());

	// Now we're down to threads that we have to wait on. So let's wait on them. We hope that in the fast case,
	// this Contexts is empty by now.
	for (FContextImpl* Context : Contexts)
	{
		Context->WaitForHandshakeAcknowledgement();
	}
}

FStoppedWorld FContextImpl::StopTheWorld()
{
	using namespace UE;
	V_DIE_IF(State & HasAccessBit);

	StoppedWorldMutex.Lock();

	TUniqueLock CreationLock(ContextCreationMutex);

	TSet<FContextImpl*> Contexts;
	{
		TUniqueLock Lock(LiveAndFreeContextsMutex);
		Contexts = *LiveContexts;
	}

	FStoppedWorld Result;
	Result.bHoldingStoppedWorldMutex = true;
	for (FContextImpl* Context : Contexts)
	{
		if (Context != this)
		{
			Result.Contexts.Push(FAccessContext(Context, EIsInHandshake::Yes));
			Context->RequestStop();
		}
	}
	for (FAccessContext Context : Result.Contexts)
	{
		Context.GetImpl()->WaitForStop();
	}
	return Result;
}

void FContextImpl::HardHandshake(TFunctionRef<void(FHardHandshakeContext)> HandshakeAction)
{
	FStoppedWorld StoppedWorld = StopTheWorld();
	HandshakeAction(FHardHandshakeContext(this, &StoppedWorld));
	StoppedWorld.CancelStop();
}

void FContextImpl::StopAllocators()
{
	V_DIE_UNLESS(StateMutex.IsLocked());
	if (IsLive())
	{
		for (FLocalAllocator& Allocator : FastSpaceAllocators)
		{
			Allocator.Stop();
		}

		for (FLocalAllocator& Allocator : AuxSpaceAllocators)
		{
			Allocator.Stop();
		}

		V_DIE_UNLESS(ThreadLocalCacheNode);
		V_DIE_UNLESS(ThreadLocalCacheNodeVersion);
		verse_heap_thread_local_cache_node_stop_local_allocators(ThreadLocalCacheNode, ThreadLocalCacheNodeVersion);
	}
}

V_NO_SANITIZE_ADDRESS void FContextImpl::MarkConservativeStack()
{
	// The thread that this context belongs to might not be the thread that calls this function. But no
	// matter whether that's the case or not, it must be the case that the thread is not in a conservative
	// stack. Only threads that have access may enter/exit the conservative stack. This function may only
	// be called for threads that do not have access.
	V_DIE_IF(InConservativeStack());
	size_t NumMarkedBefore = MarkStack.Num();
	FConservativeStackExitFrame* ExitFrame = TopExitFrame;
	while (ExitFrame)
	{
		FConservativeStackEntryFrame* EntryFrame = ExitFrame->EntryFrame;
		V_DIE_UNLESS(EntryFrame);
		V_DIE_UNLESS(reinterpret_cast<void*>(EntryFrame) > reinterpret_cast<void*>(ExitFrame));

		uintptr_t* Begin = reinterpret_cast<uintptr_t*>(ExitFrame + 1);
		uintptr_t* End = reinterpret_cast<uintptr_t*>(EntryFrame);

		for (uintptr_t* Ptr = Begin; Ptr < End; ++Ptr)
		{
			uintptr_t Value = *Ptr;

			if (uintptr_t CellBase = verse_heap_find_allocated_object_start(Value))
			{
				// This needs to be a fenced mark because we need it to happen after we think we find the
				// start of an allocated object.
				//
				// Why?
				//
				// Because we are racing with allocation and construction. The find_allocated_object_start
				// function will find objects that:
				//
				// - Were *just* allocated but not yet constructed. We don't want to scan those objects!
				// - Aren't allocated yet, but are cached for future allocation by some local allocator.
				//
				// Luckily, all such objects will have been allocated black; i.e. they would have had their
				// mark bit set before they were allocated. Libpas ensures that the setting of the mark bit
				// for black-allocated objects happens before the allocation bits are set (i.e. before
				// find_allocated_object_start would see those objects). Hence, if we ensure that we see the
				// mark bit after we find_allocated_object_start, then we will not mark those objects,
				// because we will see that their mark bit is already set.
				//
				// See the comment above find_allocated_object_start in verse_heap_inlines.h for more
				// details.

				if (reinterpret_cast<FSubspace*>(verse_heap_get_heap(CellBase)) == FHeap::AuxSpace)
				{
					MarkStack.FencedMarkAuxNonNull(reinterpret_cast<void*>(CellBase));
				}
				else
				{
					MarkStack.FencedMarkNonNull(reinterpret_cast<VCell*>(CellBase));
				}
			}
		}

		ExitFrame = EntryFrame->ExitFrame;
	}
	// TODO: Report aux memory marked as well.
	size_t NumMarkedAfter = MarkStack.Num();
	size_t NumMarked = NumMarkedAfter - NumMarkedBefore;
	if (NumMarked)
	{
		UE_LOGF(LogVerseGC, Verbose, "Conservatively marked %zu cells in %p", NumMarked, this);
	}
}

void FContextImpl::MarkReferencedCells()
{
#if WITH_EDITORONLY_DATA
	MarkStack.Mark(CellToPackage);
	MarkStack.Mark(CurrentPackage);
#endif
}

void FContextImpl::AcquireAccessSlow()
{
	using namespace UE;
	V_DIE_IF(InConservativeStack());
	for (;;)
	{
		TState OldState = State;
		V_DIE_IF(OldState & HasAccessBit);
		if (OldState & HandshakeRequestedBit)
		{
			AcknowledgeHandshakeRequest();
		}
		else if (OldState & StopRequestedBit)
		{
			TUniqueLock Lock(StateMutex);
			while (StopRequestCount)
			{
				// If the count is non-zero, then the StopRequestedBit should be set.
				V_DIE_UNLESS(State & StopRequestedBit);
				StateConditionVariable.Wait(StateMutex);
			}
			// CancelStop() should have simultaneously cleared this bit whenever it decremented the stop
			// request count to zero.
			V_DIE_IF(State & StopRequestedBit);
		}
		else
		{
			TState NewState = OldState | HasAccessBit;
			V_DIE_IF(OldState & HandshakeRequestedBit);
			V_DIE_IF(OldState & StopRequestedBit);
			V_DIE_IF(NewState & HandshakeRequestedBit);
			V_DIE_IF(NewState & StopRequestedBit);
			if (State.compare_exchange_weak(OldState, NewState))
			{
				return;
			}
		}
	}
}

void FContextImpl::RelinquishAccessSlow()
{
	using namespace UE;
	V_DIE_IF(InConservativeStack());
	for (;;)
	{
		TState OldState = State;
		V_DIE_UNLESS(OldState & HasAccessBit);
		if (OldState & HandshakeRequestedBit)
		{
			AcknowledgeHandshakeRequest();
		}
		else if (OldState & StopRequestedBit)
		{
			TUniqueLock Lock(StateMutex);
			if (!(State & HandshakeRequestedBit) && (State & StopRequestedBit))
			{
				V_DIE_UNLESS(StopRequestCount);
				StateConditionVariable.NotifyAll();

				V_DIE_IF(State & HandshakeRequestedBit);
				V_DIE_UNLESS(State & StopRequestedBit);
				V_DIE_UNLESS(StopRequestCount);
				V_DIE_UNLESS(State & HasAccessBit);

				State &= ~HasAccessBit;
				return;
			}
		}
		else
		{
			TState NewState = OldState & ~HasAccessBit;
			V_DIE_IF(OldState & HandshakeRequestedBit);
			V_DIE_IF(OldState & StopRequestedBit);
			V_DIE_IF(NewState & HandshakeRequestedBit);
			V_DIE_IF(NewState & StopRequestedBit);
			if (State.compare_exchange_weak(OldState, NewState))
			{
				return;
			}
		}
	}
}

void FContextImpl::CheckForHandshakeSlow()
{
	V_DIE_UNLESS(State & HasAccessBit);

	auto Check = [this]() {
		if (State & HandshakeRequestedBit)
		{
			AcknowledgeHandshakeRequest();
		}
		if (State & StopRequestedBit)
		{
			RelinquishAccess();
			AcquireAccess();
		}
	};

	if (InConservativeStack())
	{
		ExitConservativeStack(Check);
	}
	else
	{
		Check();
	}
}

VCell* FContextImpl::RunWeakReadBarrierNonNullSlow(VCell* Cell)
{
	V_DIE_UNLESS(Cell);

	if (FHeap::IsMarked(Cell))
	{
		return Cell;
	}
	return RunWeakReadBarrierUnmarkedWhenActive(Cell, [this](const VCell* Cell) { MarkStack.MarkNonNull(Cell); });
}

void* FContextImpl::RunAuxWeakReadBarrierNonNullSlow(void* Aux)
{
	V_DIE_UNLESS(Aux);

	if (FHeap::IsMarked(Aux))
	{
		return Aux;
	}
	return RunWeakReadBarrierUnmarkedWhenActive(Aux, [this](const void* Aux) { MarkStack.MarkAuxNonNull(Aux); });
}

template <typename Function>
void FContextImpl::AttachedOrDetachedDebuggerOrProfilerImpl(Function F)
{
	using namespace UE;
	TUniqueLock CreationLock(ContextCreationMutex);

	TSet<FContextImpl*> Contexts;
	{
		TUniqueLock Lock(LiveAndFreeContextsMutex);
		Contexts = *LiveContexts;
	}

	for (FContextImpl* Context : Contexts)
	{
		TUniqueLock StateLock(Context->StateMutex);
		F(Context);
	}
}

void FContextImpl::AttachedDebugger()
{
	AttachedOrDetachedDebuggerOrProfilerImpl([](FContextImpl* Context) {
		Context->State |= HasDebuggerBit;
	});
}
void FContextImpl::DetachedDebugger()
{
	AttachedOrDetachedDebuggerOrProfilerImpl([](FContextImpl* Context) {
		Context->State &= ~HasDebuggerBit;
	});
}

void FNativeFrame::Start(FRunningContext Context) const
{
	V_DIE_UNLESS(EffectToken.Follow() == VValue::EffectDoneMarker());
	FailureContext->Transaction.Start(Context);
}

bool FNativeFrame::IsCurrent(FAccessContext Context) const
{
	return &FailureContext->Transaction == Context.CurrentTransaction();
}

void FNativeFrame::CommitIfNoAbort(FRunningContext Context) const
{
	if (FailureContext->Transaction.IsActive())
	{
		// TODO: We are checking for this here as we don't yet have any handling for exiting the VM
		// without a concrete effect token... in which case we should not be commiting our transaction yet
		V_DIE_UNLESS(EffectToken.Follow() == VValue::EffectDoneMarker());

		FailureContext->FinishedExecuting(Context);
		FailureContext->Transaction.Commit(Context);
		FailureContext->Trail.Exit(Context);
	}
}

VFailureContext* FNativeFrame::RootFailureContext() const
{
	VFailureContext* Context = FailureContext;
	while (Context->Parent)
	{
		Context = Context->Parent.Get();
	}
	return Context;
}

void FNativeFrame::GetStackDescription(FStringBuilderBase& StringBuilder) const
{
	if (Callee)
	{
		if (const VUniqueString* Name = Callee->Name.Get(); Name && !Name->AsStringView().IsEmpty())
		{
			StringBuilder << TEXT("\t[native] ") << Name->AsStringView() << TEXT("\n");
		}
	}
}

void FContextImpl::StartComputationWatchdog()
{
	checkSlow(HeapRole == EContextHeapRole::Mutator);

	if (StartTime == 0.0)
	{
		auto WatchdogLambda = [this] {
			while (true)
			{
				UE::FEventCountToken Token = WaitForVerseEvent.PrepareWait();
				if (!bVerseIsRunning)
				{
					WaitForVerseEvent.Wait(Token);
					continue;
				}

				// Every 3s, check if the current transaction has exceeded the computation time limit
				UE::FEventCountToken StopToken = StopWatchdogEvent.PrepareWait();
				if (!bStopRequested)
				{
					StopWatchdogEvent.WaitFor(StopToken, UE::FMonotonicTimeSpan::FromSeconds(3.0f));
				}

				if (bStopRequested)
				{
					return;
				}

				if (bVerseIsRunning && !HasDebugger())
				{
					// Account for overhead time by adjusting the time limit accordingly.
					const double OverheadTime = VerseHangDetection::ShouldExcludeOverhead() ? TotalOverheadTime.load() : 0.0;

					if (VerseHangDetection::IsComputationLimitExceeded(StartTime, VerseHangDetection::VerseHangThreshold() + OverheadTime))
					{
						RequestRuntimeError();
						UE_LOGF(LogVerseVM, Log, "Current top-level transaction has exceeded its maximum running time. Possible infinite loop or excessive computation.");
					}
				}
			}
		};

		// Set to forkable as otherwise we don't actually run on UEFN's single-threaded servers
		ComputationWatchdog = FThread(
			TEXT("VVMComputationWatchdog"),
			WatchdogLambda,
			0,
			EThreadPriority::TPri_Normal,
			FThreadAffinity(),
			FThread::Forkable);

		VerseHangDetection::InstallOverheadTracking(
			/* OnOverheadBegin */ [this]() {
				// Prevent the watchdog from firing during expensive overhead scopes (e.g. stack walks).
				PauseComputationWatchdog(); },
			/* OnOverheadEnd   */ [this](double Duration) {
				// Adjust overhead time based on time spent in this overhead scope.
				AddOverheadTime(Duration);
				ResumeComputationWatchdog(); });
	}

	StartTime.store(FPlatformTime::Seconds(), std::memory_order_seq_cst);
	TotalOverheadTime.store(0.0, std::memory_order_seq_cst);
	bVerseIsRunning.store(true, std::memory_order_seq_cst);
	WaitForVerseEvent.Notify();
}

void FContextImpl::AddOverheadTime(double Duration)
{
	const double OldOverheadTime = TotalOverheadTime.load(std::memory_order_relaxed);
	TotalOverheadTime.store(OldOverheadTime + Duration, std::memory_order_seq_cst);
}

void FContextImpl::ResumeComputationWatchdog()
{
	bVerseIsRunning.store(true, std::memory_order_seq_cst);
	WaitForVerseEvent.Notify();
}

void FContextImpl::StopComputationWatchdog()
{
	VerseHangDetection::UninstallOverheadTracking();

	StartTime.store(0.0, std::memory_order_seq_cst);
	TotalOverheadTime.store(0.0, std::memory_order_seq_cst);
	bStopRequested.store(true, std::memory_order_seq_cst);
	bVerseIsRunning.store(true, std::memory_order_seq_cst);
	WaitForVerseEvent.Notify();
	StopWatchdogEvent.Notify();
	if (ComputationWatchdog.IsJoinable())
	{
		ComputationWatchdog.Join();
	}
}

VPackage* FContextImpl::SetCurrentPackage(VPackage* Package)
{
#if WITH_EDITORONLY_DATA
	// CellToPackage is currently only used by the cooker.
	// Disabling it elsewhere enables GC tests to ignore this VWeakCellMap.
	if (!IsRunningCookCommandlet())
	{
		return CurrentPackage;
	}

	if (CellToPackage == nullptr && Package != nullptr)
	{
		FAllocationContext Context(this, EIsInHandshake::No);
		CellToPackage = &VWeakCellMap::New(Context);
		RunWriteBarrierNonNull(CellToPackage);
	}

	VPackage* OldPackage = CurrentPackage;
	CurrentPackage = Package;
	RunWriteBarrier(Package);
	return OldPackage;
#else
	return nullptr;
#endif
}

void FContextImpl::RecordCell(VCell* Cell)
{
#if WITH_EDITORONLY_DATA
	if (CurrentPackage != nullptr && Cell->GetEmergentType()->CppClassInfo->SerializeIdentity)
	{
		FAllocationContext Context(this, EIsInHandshake::No);
		CellToPackage->Add(Context, Cell, CurrentPackage);
	}
#endif
}

VPackage* FContextImpl::PackageForCell(VCell* Cell)
{
#if WITH_EDITORONLY_DATA
	if (CellToPackage != nullptr)
	{
		FAccessContext Context(this, EIsInHandshake::No);
		if (VCell* Package = CellToPackage->Find(Context, Cell))
		{
			return &Package->StaticCast<VPackage>();
		}
	}
#endif

	return nullptr;
}

FOpResult FAccessContext::HandleAutoRTFMFailure(AutoRTFM::ETransactionStatus Status)
{
	FNativeFrame* const Native = NativeFrame();

	switch (Status)
	{
		case AutoRTFM::ETransactionStatus::AbortedByRequest:
		{
			// AutoRTFM has already aborted the top-most transaction.
			constexpr auto AbortMode = FTransaction::EAbortMode::AutoRTFMTransactionAlreadyAborted;
			Native->FailureContext->Fail<AbortMode>(*this);
			return FOpResult::Fail;
		}

		case AutoRTFM::ETransactionStatus::AbortedByLanguage:
		{
			// Treat an AutoRTFM language failure (e.g. reaching an unsupported instruction)
			// as a runtime failure.
			const ERuntimeDiagnostic Diagnostic = ERuntimeDiagnostic::ErrRuntime_TransactionAbortedByLanguage;
			const SRuntimeDiagnosticInfo& DiagnosticInfo = GetRuntimeDiagnosticInfo(Diagnostic);
			RaiseVerseRuntimeError(Diagnostic, FText::FromString(DiagnosticInfo.Description));
		}
			return FOpResult::Error;

		case AutoRTFM::ETransactionStatus::AbortedByCascadingAbort:
		case AutoRTFM::ETransactionStatus::AbortedByCascadingRetry:
		{
			// AutoRTFM will have already rolled-back and popped all of its transactions.
			constexpr auto AbortMode = FTransaction::EAbortMode::AutoRTFMTransactionAlreadyAborted;
			// Mark the root failure context as failed and revert the trail log.
			Native->RootFailureContext()->Fail<AbortMode>(*this);
			return FOpResult::Error;
		}

		default:
			V_DIE("Unexpected EContextStatus value: %d", static_cast<int>(Status));
			return FOpResult::Error;
	}
}

} // namespace Verse
#endif // WITH_VERSE_VM || defined(__INTELLISENSE__)
