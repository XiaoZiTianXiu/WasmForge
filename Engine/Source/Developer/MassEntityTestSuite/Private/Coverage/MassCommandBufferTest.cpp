// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AITestsCommon.h"
#include "MassEntityManager.h"
#include "MassEntityTestTypes.h"
#include "MassCommandBuffer.h"
#include "MassCommands.h"
#include "MassEntityView.h"

#define LOCTEXT_NAMESPACE "MassTest"

UE_DISABLE_OPTIMIZATION_SHIP

namespace UE::Mass::Test::Coverage
{

struct FCommands_CancelCommands : FEntityTestBase
{
	virtual bool InstantTest() override
	{
		CA_ASSUME(EntityManager);

		const FMassEntityHandle Entity = EntityManager->CreateEntity(FloatsArchetype);

		// Queue commands
		EntityManager->Defer().AddFragment<FTestFragment_Int>(Entity);
		EntityManager->Defer().AddTag<FTestTag_A>(Entity);

		// Cancel all pending commands
		EntityManager->Defer().CancelCommands();

		// Flush -- should be a no-op
		EntityManager->FlushCommands();

		// Entity should still be in FloatsArchetype with no Int fragment and no tag
		AITEST_EQUAL("Entity still in original archetype", EntityManager->GetArchetypeForEntity(Entity), FloatsArchetype);

		FMassEntityView View(*EntityManager, Entity);
		AITEST_NULL("FTestFragment_Int should NOT be present", View.GetFragmentDataPtr<FTestFragment_Int>());
		AITEST_FALSE("FTestTag_A should NOT be present", View.HasTag<FTestTag_A>());

		return true;
	}
};
IMPLEMENT_AI_INSTANT_TEST(FCommands_CancelCommands, "System.Mass.Coverage.CommandBuffer.CancelCommands");

struct FCommands_MoveAppend : FEntityTestBase
{
	virtual bool InstantTest() override
	{
		CA_ASSUME(EntityManager);

		const FMassEntityHandle Entity = EntityManager->CreateEntity(EmptyArchetype);

		// Use the entity manager's deferred command buffer to build up commands,
		// then test MoveAppend by creating a separate buffer and merging it in.
		// Note: FMassCommandBuffer() has a default constructor only, and Flush() is private
		// (only callable by FMassEntityManager). So we work through EntityManager->Defer().
		FMassCommandBuffer SeparateBuffer;
		SeparateBuffer.AddFragment<FTestFragment_Int>(Entity);

		AITEST_TRUE("Separate buffer has pending commands", SeparateBuffer.HasPendingCommands());

		// Add Float via the manager's deferred buffer
		EntityManager->Defer().AddFragment<FTestFragment_Float>(Entity);

		// MoveAppend the separate buffer into the manager's deferred buffer
		EntityManager->Defer().MoveAppend(SeparateBuffer);

		AITEST_FALSE("Separate buffer is empty after MoveAppend", SeparateBuffer.HasPendingCommands());
		AITEST_TRUE("Deferred buffer has pending commands after MoveAppend", EntityManager->Defer().HasPendingCommands());

		// Flush via the entity manager -- both commands should execute
		EntityManager->FlushCommands();

		FMassEntityView View(*EntityManager, Entity);
		AITEST_NOT_NULL("Entity has FTestFragment_Float after flush", View.GetFragmentDataPtr<FTestFragment_Float>());
		AITEST_NOT_NULL("Entity has FTestFragment_Int after flush", View.GetFragmentDataPtr<FTestFragment_Int>());

		return true;
	}
};
IMPLEMENT_AI_INSTANT_TEST(FCommands_MoveAppend, "System.Mass.Coverage.CommandBuffer.MoveAppend");

struct FCommands_HasPendingCommands : FEntityTestBase
{
	virtual bool InstantTest() override
	{
		CA_ASSUME(EntityManager);

		AITEST_FALSE("No pending commands initially", EntityManager->Defer().HasPendingCommands());

		const FMassEntityHandle Entity = EntityManager->CreateEntity(FloatsArchetype);
		EntityManager->Defer().AddTag<FTestTag_A>(Entity);

		AITEST_TRUE("Has pending commands after AddTag", EntityManager->Defer().HasPendingCommands());

		EntityManager->FlushCommands();

		AITEST_FALSE("No pending commands after flush", EntityManager->Defer().HasPendingCommands());

		return true;
	}
};
IMPLEMENT_AI_INSTANT_TEST(FCommands_HasPendingCommands, "System.Mass.Coverage.CommandBuffer.HasPendingCommands");

// Regression test: PushCommand used to double-forward its pack -- once into
// UE::Mass::Debug::CallCheckBreakpoints and again into Instance.Add. For
// CheckBreakpoints templates taking args by value (e.g. FMassCommandDestroyEntities),
// the first forward moved the pack out and Instance.Add saw empty arguments,
// silently dropping the payload. Only manifests with WITH_MASSENTITY_DEBUG.
struct FCommands_PushCommand_RvalueArrayNotConsumedByBreakpointCheck : FEntityTestBase
{
	virtual bool InstantTest() override
	{
		CA_ASSUME(EntityManager);

		constexpr int32 EntityCount = 5;
		TArray<FMassEntityHandle> EntitiesToDestroy;
		EntityManager->BatchCreateEntities(FloatsArchetype, EntityCount, EntitiesToDestroy);

		// Keep a snapshot so we can verify destruction after EntitiesToDestroy is moved from.
		const TArray<FMassEntityHandle> Snapshot = EntitiesToDestroy;

		for (const FMassEntityHandle& Entity : Snapshot)
		{
			AITEST_TRUE("Entity should be valid after creation", EntityManager->IsEntityValid(Entity));
		}

		// Routes through PushCommand<FMassCommandDestroyEntities>(TArray<FMassEntityHandle>&&)
		// whose CheckBreakpoints<T>(T Entity) accepts by value -- the regression path.
		EntityManager->Defer().DestroyEntities(MoveTemp(EntitiesToDestroy));
		EntityManager->FlushCommands();

		for (const FMassEntityHandle& Entity : Snapshot)
		{
			AITEST_FALSE("Entity should have been destroyed after FlushCommands", EntityManager->IsEntityValid(Entity));
		}

		return true;
	}
};
IMPLEMENT_AI_INSTANT_TEST(FCommands_PushCommand_RvalueArrayNotConsumedByBreakpointCheck, "System.Mass.Coverage.CommandBuffer.PushCommand_RvalueArrayNotConsumedByBreakpointCheck");

// Companion regression test for the template-template PushCommand overload:
//   PushCommand<template<typename...> typename TCommand, typename... TArgs>(const FMassEntityHandle, TArgs&&...)
// At some point, this overload forwarded InArgs into CallCheckBreakpoints and then again into Instance.Add.
// Against a command whose CheckBreakpoints takes args by value (FMassCommandAddFragmentInstances), an rvalue
// fragment with heap payload was moved out during the check and arrived empty at Instance.Add, silently dropping its data.
// Uses FTestFragment_Array (non-trivial TArray payload) to make the drop observable.
struct FCommands_PushCommand_TemplateTemplate_RvalueFragmentNotConsumedByBreakpointCheck : FEntityTestBase
{
	virtual bool InstantTest() override
	{
		CA_ASSUME(EntityManager);

		const FMassEntityHandle Entity = EntityManager->CreateEntity(EmptyArchetype);
		AITEST_TRUE("Entity should be valid after creation", EntityManager->IsEntityValid(Entity));

		FTestFragment_Array Fragment;
		Fragment.Value = { 11, 22, 33, 44, 55 };
		const int32 ExpectedNum = Fragment.Value.Num();
		const int32 ExpectedFirst = Fragment.Value[0];
		const int32 ExpectedLast = Fragment.Value[ExpectedNum - 1];

		// Routes through PushCommand<FMassCommandAddFragmentInstances, FTestFragment_Array>(Entity, TArgs&&...)
		// -- the template-template overload that variadic-command templates (AddFragmentInstances, BuildEntity, ...) hit.
		EntityManager->Defer().PushCommand<FMassCommandAddFragmentInstances>(Entity, MoveTemp(Fragment));
		EntityManager->FlushCommands();

		FMassEntityView View(*EntityManager, Entity);
		const FTestFragment_Array* Result = View.GetFragmentDataPtr<FTestFragment_Array>();
		AITEST_NOT_NULL("FTestFragment_Array should have been added", Result);
		AITEST_EQUAL("Array size must survive rvalue push through breakpoint check", Result->Value.Num(), ExpectedNum);
		AITEST_EQUAL("Array first element preserved", Result->Value[0], ExpectedFirst);
		AITEST_EQUAL("Array last element preserved", Result->Value[ExpectedNum - 1], ExpectedLast);

		return true;
	}
};
IMPLEMENT_AI_INSTANT_TEST(FCommands_PushCommand_TemplateTemplate_RvalueFragmentNotConsumedByBreakpointCheck, "System.Mass.Coverage.CommandBuffer.PushCommand_TemplateTemplate_RvalueFragmentNotConsumedByBreakpointCheck");

#if WITH_MASSENTITY_DEBUG
// Regression test: the full breakpoint evaluation pipeline (UE::Mass::Debug::CallCheckBreakpoints -> TCommand::CheckBreakpoints -> inner
// FBreakpoint helpers) must not copy its fragment arguments.
// Exercises every MassCommands.h command type that declares a static CheckBreakpoints method,
// parameterizing fragment-bearing ones with FTestFragment_CopyProbe so any by-value parameter
// in any layer trips the probe's copy counter. Errors are accumulated so a single regression
// does not mask other commands in the same run.
struct FCommands_CheckBreakpoints_NoCopies : FEntityTestBase
{
	virtual bool InstantTest() override
	{
		// Sanity: ensure the probe's counters actually work, so 0 results mean something.
		// `B(A)` (lvalue) and `B(MoveTemp(A))` (rvalue) are constructions the compiler may
		// not elide, so each counter should observe exactly one bump.
		{
			FTestFragment_CopyProbe::ResetCounts();
			FTestFragment_CopyProbe A;
			FTestFragment_CopyProbe B(A);
			(void)B;
			AITEST_EQUAL("Probe sanity: copy ctor bumps CopyCount", FTestFragment_CopyProbe::GetCopyCount(), 1);
			AITEST_EQUAL("Probe sanity: copy ctor leaves MoveCount alone", FTestFragment_CopyProbe::GetMoveCount(), 0);
		}
		{
			FTestFragment_CopyProbe::ResetCounts();
			FTestFragment_CopyProbe A;
			FTestFragment_CopyProbe B(MoveTemp(A));
			(void)B;
			AITEST_EQUAL("Probe sanity: move ctor bumps MoveCount", FTestFragment_CopyProbe::GetMoveCount(), 1);
			AITEST_EQUAL("Probe sanity: move ctor leaves CopyCount alone", FTestFragment_CopyProbe::GetCopyCount(), 0);
		}

		const FMassEntityHandle EntityHandle;
		const TArray<FMassEntityHandle> EntitiesArray;
		const TConstArrayView<FMassEntityHandle> EntitiesView = EntitiesArray;

		FTestFragment_CopyProbe Probe;
		FTestFragment_CopyProbe Probe1;
		FTestFragment_CopyProbe Probe2;

		bool bPipelineClean = true;
		auto AssertNoCopiesOrMoves = [this, &bPipelineClean](const TCHAR* Label)
		{
			const int32 Copies = FTestFragment_CopyProbe::GetCopyCount();
			const int32 Moves = FTestFragment_CopyProbe::GetMoveCount();
			if (Copies != 0 || Moves != 0)
			{
				GetTestRunner().AddError(FString::Printf(TEXT("%s: expected 0 copies and 0 moves, saw %d copies and %d moves"), Label, Copies, Moves));
				bPipelineClean = false;
			}
		};

		// --- Fragment-instance-bearing commands (the layers where by-value would bite) ---

		// FMassCommandAddFragmentInstances<TOthers...>::CheckBreakpoints(handle, TOthers...)
		FTestFragment_CopyProbe::ResetCounts();
		UE::Mass::Debug::CallCheckBreakpoints<FMassCommandAddFragmentInstances<FTestFragment_CopyProbe>>(EntityHandle, Probe);
		AssertNoCopiesOrMoves(TEXT("FMassCommandAddFragmentInstances<single>"));

		FTestFragment_CopyProbe::ResetCounts();
		UE::Mass::Debug::CallCheckBreakpoints<FMassCommandAddFragmentInstances<FTestFragment_CopyProbe, FTestFragment_CopyProbe>>(EntityHandle, Probe1, Probe2);
		AssertNoCopiesOrMoves(TEXT("FMassCommandAddFragmentInstances<pack>"));

		// FMassCommandBuildEntity<TOthers...> inherits CheckBreakpoints from AddFragmentInstances.
		// (Covered for documentation; its Add() override uses CheckCreateEntityBreakpoints, which
		//  is not a static CheckBreakpoints and is out of scope for this test.)
		FTestFragment_CopyProbe::ResetCounts();
		UE::Mass::Debug::CallCheckBreakpoints<FMassCommandBuildEntity<FTestFragment_CopyProbe>>(EntityHandle, Probe);
		AssertNoCopiesOrMoves(TEXT("FMassCommandBuildEntity"));

		// Note: FMassCommandBuildEntityWithSharedFragments has no CheckBreakpoints method --
		// breakpoint firing for that command lives in its Add() override (which folds shared
		// fragment types into the check). The deprecated FMassCommand*Internal variants still
		// take fragments by value; they are scheduled for removal in 5.9 and intentionally
		// not covered here.

		// --- Commands whose CheckBreakpoints take only handles/views ---
		// These signatures don't accept fragment instances, so the fragment-copy probe can't
		// observe anything here. The calls are still made so that (a) a future addition of a
		// by-value fragment parameter to these signatures shows up on the probe, and (b) the
		// instantiations themselves compile. Note: the probe cannot detect a TArray<FMassEntityHandle>
		// copy if FMassCommandDestroyEntities::CheckBreakpoints<T>(T) ever regresses to by-value --
		// that class of regression is caught by PushCommand_RvalueArrayNotConsumedByBreakpointCheck.

		// FMassCommandDestroyEntities::CheckBreakpoints<T>(T Entity)
		FTestFragment_CopyProbe::ResetCounts();
		UE::Mass::Debug::CallCheckBreakpoints<FMassCommandDestroyEntities>(EntityHandle);
		UE::Mass::Debug::CallCheckBreakpoints<FMassCommandDestroyEntities>(EntitiesView);
		AssertNoCopiesOrMoves(TEXT("FMassCommandDestroyEntities"));

		// FMassCommandRemoveElements<TTypes...>::CheckBreakpoints(handle|view)
		FTestFragment_CopyProbe::ResetCounts();
		UE::Mass::Debug::CallCheckBreakpoints<FMassCommandRemoveElements<FTestFragment_CopyProbe>>(EntityHandle);
		UE::Mass::Debug::CallCheckBreakpoints<FMassCommandRemoveElements<FTestFragment_CopyProbe>>(EntitiesView);
		AssertNoCopiesOrMoves(TEXT("FMassCommandRemoveElements"));

		// FMassCommandAddElements<TTypes...>::CheckBreakpoints(handle|view)
		FTestFragment_CopyProbe::ResetCounts();
		UE::Mass::Debug::CallCheckBreakpoints<FMassCommandAddElements<FTestFragment_CopyProbe>>(EntityHandle);
		UE::Mass::Debug::CallCheckBreakpoints<FMassCommandAddElements<FTestFragment_CopyProbe>>(EntitiesView);
		AssertNoCopiesOrMoves(TEXT("FMassCommandAddElements"));

		// FMassCommandSwapTags<TOld, TNew>::CheckBreakpoints(handle|view)
		FTestFragment_CopyProbe::ResetCounts();
		UE::Mass::Debug::CallCheckBreakpoints<FMassCommandSwapTags<FTestTag_A, FTestTag_B>>(EntityHandle);
		UE::Mass::Debug::CallCheckBreakpoints<FMassCommandSwapTags<FTestTag_A, FTestTag_B>>(EntitiesView);
		AssertNoCopiesOrMoves(TEXT("FMassCommandSwapTags"));

		return bPipelineClean;
	}
};
IMPLEMENT_AI_INSTANT_TEST(FCommands_CheckBreakpoints_NoCopies, "System.Mass.Coverage.CommandBuffer.CheckBreakpoints_NoCopies");
#endif // WITH_MASSENTITY_DEBUG

} // UE::Mass::Test::Coverage

UE_ENABLE_OPTIMIZATION_SHIP

#undef LOCTEXT_NAMESPACE
