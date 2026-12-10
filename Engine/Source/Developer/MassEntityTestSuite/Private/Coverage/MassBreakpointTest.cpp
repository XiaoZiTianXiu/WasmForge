// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AITestsCommon.h"
#include "MassDebuggerBreakpoints.h"

#if WITH_MASSENTITY_DEBUG

#include "MassEntityManager.h"
#include "MassEntityTestTypes.h"
#include "MassCommandBuffer.h"
#include "MassDebugger.h"
#include "MassEntityTypes.h"
#include "Mass/TestableEnsures.h"

#define LOCTEXT_NAMESPACE "MassTest"

UE_DISABLE_OPTIMIZATION_SHIP

namespace UE::Mass::Test::Coverage
{

// Tests that trigger MASS_BREAKPOINT(...) paths must suppress the underlying UE_DEBUG_BREAK() so an attached debugger is not halted.
// Each test body declares a local UE::Mass::Test::FInProgressTestScope to bound the suppression to the test execution window.
// Validation still runs via HitCount and CheckXxxBreakpoints return values.

//-----------------------------------------------------------------------------
// Helper: configure a breakpoint for element add or remove (fragments, tags, shared, sparse)
//-----------------------------------------------------------------------------
static void SetupElementBreakpoint(
	FMassEntityManager& EntityManager,
	UE::Mass::Debug::FBreakpoint::ETriggerType TriggerType,
	const UScriptStruct* ElementType,
	bool bEnabled = true)
{
	UE::Mass::Debug::FBreakpoint& Bp = FMassDebugger::CreateBreakpoint(EntityManager);
	Bp.TriggerType = TriggerType;
	Bp.Trigger.Set<TObjectKey<const UScriptStruct>>(ElementType);
	Bp.bEnabled = bEnabled;
	FMassDebugger::RefreshBreakpoints();
}

// Breakpoint for entity lifecycle events (EntityCreate / EntityDestroy) - no fragment type filter.
static void SetupEntityLifecycleBreakpoint(
	FMassEntityManager& EntityManager,
	UE::Mass::Debug::FBreakpoint::ETriggerType TriggerType)
{
	UE::Mass::Debug::FBreakpoint& Bp = FMassDebugger::CreateBreakpoint(EntityManager);
	Bp.TriggerType = TriggerType;
	Bp.FilterType = UE::Mass::Debug::FBreakpoint::EFilterType::None;
	Bp.bEnabled = true;
	FMassDebugger::RefreshBreakpoints();
}

// Build a FMassArchetypeSharedFragmentValues containing a mutable shared fragment instance.
static FMassArchetypeSharedFragmentValues MakeSharedValues_Int(int32 Value = 0)
{
	FMassArchetypeSharedFragmentValues Values;
	Values.Add(FSharedStruct::Make<FTestSharedFragment_Int>(Value));
	Values.Sort();
	return Values;
}

// Build a FMassArchetypeSharedFragmentValues containing a const shared fragment instance.
static FMassArchetypeSharedFragmentValues MakeSharedValues_ConstInt(int32 Value = 0)
{
	FMassArchetypeSharedFragmentValues Values;
	Values.Add(FConstSharedStruct::Make<FTestConstSharedFragment_Int>(Value));
	Values.Sort();
	return Values;
}

//=============================================================================
// Bug 1: TagAdd/TagRemove breakpoints
//=============================================================================

struct FBreakpoint_TagAddMatchesTag : FEntityTestBase
{
	virtual bool InstantTest() override
	{
		FInProgressTestScope Scope;
		CA_ASSUME(EntityManager);
		const FMassEntityHandle Entity = EntityManager->CreateEntity(EmptyArchetype);

		SetupElementBreakpoint(*EntityManager,
			UE::Mass::Debug::FBreakpoint::ETriggerType::TagAdd,
			FTestTag_A::StaticStruct());

		const bool bHit = UE::Mass::Debug::FBreakpoint::CheckElementAddBreakpoints(Entity, FTestTag_A::StaticStruct());
		AITEST_TRUE("TagAdd breakpoint should match tag type", bHit);

		FMassDebugger::ClearAllBreakpoints();
		return true;
	}
};
IMPLEMENT_AI_INSTANT_TEST(FBreakpoint_TagAddMatchesTag, "System.Mass.Coverage.Breakpoint.TagAddMatchesTag");

struct FBreakpoint_TagRemoveMatchesTag : FEntityTestBase
{
	virtual bool InstantTest() override
	{
		FInProgressTestScope Scope;
		CA_ASSUME(EntityManager);
		const FMassEntityHandle Entity = EntityManager->CreateEntity(EmptyArchetype);

		SetupElementBreakpoint(*EntityManager,
			UE::Mass::Debug::FBreakpoint::ETriggerType::TagRemove,
			FTestTag_A::StaticStruct());

		const bool bHit = UE::Mass::Debug::FBreakpoint::CheckElementRemoveBreakpoints(Entity, FTestTag_A::StaticStruct());
		AITEST_TRUE("TagRemove breakpoint should match tag type", bHit);

		FMassDebugger::ClearAllBreakpoints();
		return true;
	}
};
IMPLEMENT_AI_INSTANT_TEST(FBreakpoint_TagRemoveMatchesTag, "System.Mass.Coverage.Breakpoint.TagRemoveMatchesTag");

struct FBreakpoint_TagAddDoesNotMatchFragment : FEntityTestBase
{
	virtual bool InstantTest() override
	{
		FInProgressTestScope Scope;
		CA_ASSUME(EntityManager);
		const FMassEntityHandle Entity = EntityManager->CreateEntity(EmptyArchetype);

		SetupElementBreakpoint(*EntityManager,
			UE::Mass::Debug::FBreakpoint::ETriggerType::TagAdd,
			FTestTag_A::StaticStruct());

		// Check against a fragment type — should NOT match a TagAdd breakpoint
		const bool bHit = UE::Mass::Debug::FBreakpoint::CheckElementAddBreakpoints(Entity, FTestFragment_Int::StaticStruct());
		AITEST_FALSE("TagAdd breakpoint should not match a different fragment type", bHit);

		FMassDebugger::ClearAllBreakpoints();
		return true;
	}
};
IMPLEMENT_AI_INSTANT_TEST(FBreakpoint_TagAddDoesNotMatchFragment, "System.Mass.Coverage.Breakpoint.TagAddDoesNotMatchFragment");

struct FBreakpoint_FragmentAddDoesNotMatchDifferentTag : FEntityTestBase
{
	virtual bool InstantTest() override
	{
		FInProgressTestScope Scope;
		CA_ASSUME(EntityManager);
		const FMassEntityHandle Entity = EntityManager->CreateEntity(EmptyArchetype);

		SetupElementBreakpoint(*EntityManager,
			UE::Mass::Debug::FBreakpoint::ETriggerType::FragmentAdd,
			FTestFragment_Int::StaticStruct());

		// Check against a tag type — should NOT match because the UScriptStruct doesn't match
		const bool bHit = UE::Mass::Debug::FBreakpoint::CheckElementAddBreakpoints(Entity, FTestTag_A::StaticStruct());
		AITEST_FALSE("FragmentAdd breakpoint for Int should not match tag type", bHit);

		FMassDebugger::ClearAllBreakpoints();
		return true;
	}
};
IMPLEMENT_AI_INSTANT_TEST(FBreakpoint_FragmentAddDoesNotMatchDifferentTag, "System.Mass.Coverage.Breakpoint.FragmentAddDoesNotMatchTag");

//=============================================================================
// Command breakpoints: SwapTags
//=============================================================================

struct FBreakpoint_SwapTagsTriggersRemove : FEntityTestBase
{
	virtual bool InstantTest() override
	{
		FInProgressTestScope Scope;
		CA_ASSUME(EntityManager);
		const FMassEntityHandle Entity = EntityManager->CreateEntity(EmptyArchetype);

		SetupElementBreakpoint(*EntityManager,
			UE::Mass::Debug::FBreakpoint::ETriggerType::TagRemove,
			FTestTag_A::StaticStruct());

		// Push SwapTags — should trigger TagRemove for TOld
		EntityManager->Defer().SwapTags<FTestTag_A, FTestTag_B>(Entity);

		// Find the breakpoint and check HitCount
		TArray<UE::Mass::Debug::FBreakpoint>& Breakpoints = FMassDebugger::GetBreakpoints(*EntityManager);
		AITEST_TRUE("Should have at least one breakpoint", Breakpoints.Num() > 0);
		AITEST_TRUE("TagRemove breakpoint should have been hit", Breakpoints[0].HitCount > 0);

		EntityManager->Defer().CancelCommands();
		FMassDebugger::ClearAllBreakpoints();
		return true;
	}
};
IMPLEMENT_AI_INSTANT_TEST(FBreakpoint_SwapTagsTriggersRemove, "System.Mass.Coverage.Breakpoint.SwapTagsTriggersRemove");

struct FBreakpoint_SwapTagsTriggersAdd : FEntityTestBase
{
	virtual bool InstantTest() override
	{
		FInProgressTestScope Scope;
		CA_ASSUME(EntityManager);
		const FMassEntityHandle Entity = EntityManager->CreateEntity(EmptyArchetype);

		SetupElementBreakpoint(*EntityManager,
			UE::Mass::Debug::FBreakpoint::ETriggerType::TagAdd,
			FTestTag_B::StaticStruct());

		EntityManager->Defer().SwapTags<FTestTag_A, FTestTag_B>(Entity);

		TArray<UE::Mass::Debug::FBreakpoint>& Breakpoints = FMassDebugger::GetBreakpoints(*EntityManager);
		AITEST_TRUE("Should have at least one breakpoint", Breakpoints.Num() > 0);
		AITEST_TRUE("TagAdd breakpoint should have been hit", Breakpoints[0].HitCount > 0);

		EntityManager->Defer().CancelCommands();
		FMassDebugger::ClearAllBreakpoints();
		return true;
	}
};
IMPLEMENT_AI_INSTANT_TEST(FBreakpoint_SwapTagsTriggersAdd, "System.Mass.Coverage.Breakpoint.SwapTagsTriggersAdd");

//=============================================================================
// Command breakpoints: Runtime-typed commands
//=============================================================================

struct FBreakpoint_AddElementRuntime : FEntityTestBase
{
	virtual bool InstantTest() override
	{
		FInProgressTestScope Scope;
		CA_ASSUME(EntityManager);
		const FMassEntityHandle Entity = EntityManager->CreateEntity(EmptyArchetype);

		SetupElementBreakpoint(*EntityManager,
			UE::Mass::Debug::FBreakpoint::ETriggerType::FragmentAdd,
			FTestFragment_Int::StaticStruct());

		FMassCommandAddElement& Cmd = EntityManager->Defer().PushUniqueCommand<FMassCommandAddElement>(FTestFragment_Int::StaticStruct());
		Cmd.Add(Entity);

		TArray<UE::Mass::Debug::FBreakpoint>& Breakpoints = FMassDebugger::GetBreakpoints(*EntityManager);
		AITEST_TRUE("Should have at least one breakpoint", Breakpoints.Num() > 0);
		AITEST_TRUE("FragmentAdd breakpoint should have been hit by runtime AddElement", Breakpoints[0].HitCount > 0);

		EntityManager->Defer().CancelCommands();
		FMassDebugger::ClearAllBreakpoints();
		return true;
	}
};
IMPLEMENT_AI_INSTANT_TEST(FBreakpoint_AddElementRuntime, "System.Mass.Coverage.Breakpoint.AddElementRuntime");

struct FBreakpoint_RemoveElementRuntime : FEntityTestBase
{
	virtual bool InstantTest() override
	{
		FInProgressTestScope Scope;
		CA_ASSUME(EntityManager);
		const FMassEntityHandle Entity = EntityManager->CreateEntity(IntsArchetype);

		SetupElementBreakpoint(*EntityManager,
			UE::Mass::Debug::FBreakpoint::ETriggerType::FragmentRemove,
			FTestFragment_Int::StaticStruct());

		FMassCommandRemoveElement& Cmd = EntityManager->Defer().PushUniqueCommand<FMassCommandRemoveElement>(FTestFragment_Int::StaticStruct());
		Cmd.Add(Entity);

		TArray<UE::Mass::Debug::FBreakpoint>& Breakpoints = FMassDebugger::GetBreakpoints(*EntityManager);
		AITEST_TRUE("Should have at least one breakpoint", Breakpoints.Num() > 0);
		AITEST_TRUE("FragmentRemove breakpoint should have been hit by runtime RemoveElement", Breakpoints[0].HitCount > 0);

		EntityManager->Defer().CancelCommands();
		FMassDebugger::ClearAllBreakpoints();
		return true;
	}
};
IMPLEMENT_AI_INSTANT_TEST(FBreakpoint_RemoveElementRuntime, "System.Mass.Coverage.Breakpoint.RemoveElementRuntime");

struct FBreakpoint_AddElementListRuntime : FEntityTestBase
{
	virtual bool InstantTest() override
	{
		FInProgressTestScope Scope;
		CA_ASSUME(EntityManager);
		const FMassEntityHandle Entity = EntityManager->CreateEntity(EmptyArchetype);

		SetupElementBreakpoint(*EntityManager,
			UE::Mass::Debug::FBreakpoint::ETriggerType::FragmentAdd,
			FTestFragment_Float::StaticStruct());

		const UScriptStruct* Types[] = { FTestFragment_Int::StaticStruct(), FTestFragment_Float::StaticStruct() };
		FMassCommandAddElementList& Cmd = EntityManager->Defer().PushUniqueCommand<FMassCommandAddElementList>(Types);
		Cmd.Add(Entity);

		TArray<UE::Mass::Debug::FBreakpoint>& Breakpoints = FMassDebugger::GetBreakpoints(*EntityManager);
		AITEST_TRUE("Should have at least one breakpoint", Breakpoints.Num() > 0);
		AITEST_TRUE("FragmentAdd breakpoint should have been hit by runtime AddElementList", Breakpoints[0].HitCount > 0);

		EntityManager->Defer().CancelCommands();
		FMassDebugger::ClearAllBreakpoints();
		return true;
	}
};
IMPLEMENT_AI_INSTANT_TEST(FBreakpoint_AddElementListRuntime, "System.Mass.Coverage.Breakpoint.AddElementListRuntime");

struct FBreakpoint_RemoveElementListRuntime : FEntityTestBase
{
	virtual bool InstantTest() override
	{
		FInProgressTestScope Scope;
		CA_ASSUME(EntityManager);
		const FMassEntityHandle Entity = EntityManager->CreateEntity(FloatsArchetype);

		SetupElementBreakpoint(*EntityManager,
			UE::Mass::Debug::FBreakpoint::ETriggerType::FragmentRemove,
			FTestFragment_Float::StaticStruct());

		const UScriptStruct* Types[] = { FTestFragment_Float::StaticStruct() };
		FMassCommandRemoveElementList& Cmd = EntityManager->Defer().PushUniqueCommand<FMassCommandRemoveElementList>(Types);
		Cmd.Add(Entity);

		TArray<UE::Mass::Debug::FBreakpoint>& Breakpoints = FMassDebugger::GetBreakpoints(*EntityManager);
		AITEST_TRUE("Should have at least one breakpoint", Breakpoints.Num() > 0);
		AITEST_TRUE("FragmentRemove breakpoint should have been hit by runtime RemoveElementList", Breakpoints[0].HitCount > 0);

		EntityManager->Defer().CancelCommands();
		FMassDebugger::ClearAllBreakpoints();
		return true;
	}
};
IMPLEMENT_AI_INSTANT_TEST(FBreakpoint_RemoveElementListRuntime, "System.Mass.Coverage.Breakpoint.RemoveElementListRuntime");

//=============================================================================
// FMassCommandDestroyEntities
//=============================================================================

struct FBreakpoint_DestroyEntities : FEntityTestBase
{
	virtual bool InstantTest() override
	{
		FInProgressTestScope Scope;
		CA_ASSUME(EntityManager);
		const FMassEntityHandle Entity = EntityManager->CreateEntity(FloatsArchetype);

		SetupEntityLifecycleBreakpoint(*EntityManager, UE::Mass::Debug::FBreakpoint::ETriggerType::EntityDestroy);

		EntityManager->Defer().DestroyEntity(Entity);

		TArray<UE::Mass::Debug::FBreakpoint>& Breakpoints = FMassDebugger::GetBreakpoints(*EntityManager);
		AITEST_TRUE("Should have at least one breakpoint", Breakpoints.Num() > 0);
		AITEST_TRUE("EntityDestroy breakpoint should have been hit", Breakpoints[0].HitCount > 0);

		EntityManager->Defer().CancelCommands();
		FMassDebugger::ClearAllBreakpoints();
		return true;
	}
};
IMPLEMENT_AI_INSTANT_TEST(FBreakpoint_DestroyEntities, "System.Mass.Coverage.Breakpoint.DestroyEntities");

//=============================================================================
// FMassCommandAddElements<T> (compile-time, cross-chunk batching)
//=============================================================================

struct FBreakpoint_AddElements_Fragment : FEntityTestBase
{
	virtual bool InstantTest() override
	{
		FInProgressTestScope Scope;
		CA_ASSUME(EntityManager);
		const FMassEntityHandle Entity = EntityManager->CreateEntity(EmptyArchetype);

		SetupElementBreakpoint(*EntityManager,
			UE::Mass::Debug::FBreakpoint::ETriggerType::FragmentAdd,
			FTestFragment_Int::StaticStruct());

		EntityManager->Defer().AddElements<FTestFragment_Int>(Entity);

		TArray<UE::Mass::Debug::FBreakpoint>& Breakpoints = FMassDebugger::GetBreakpoints(*EntityManager);
		AITEST_TRUE("Should have at least one breakpoint", Breakpoints.Num() > 0);
		AITEST_TRUE("FragmentAdd breakpoint should fire for compile-time AddElements (Fragment)", Breakpoints[0].HitCount > 0);

		EntityManager->Defer().CancelCommands();
		FMassDebugger::ClearAllBreakpoints();
		return true;
	}
};
IMPLEMENT_AI_INSTANT_TEST(FBreakpoint_AddElements_Fragment, "System.Mass.Coverage.Breakpoint.AddElements_Fragment");

struct FBreakpoint_AddElements_Tag : FEntityTestBase
{
	virtual bool InstantTest() override
	{
		FInProgressTestScope Scope;
		CA_ASSUME(EntityManager);
		const FMassEntityHandle Entity = EntityManager->CreateEntity(EmptyArchetype);

		SetupElementBreakpoint(*EntityManager,
			UE::Mass::Debug::FBreakpoint::ETriggerType::TagAdd,
			FTestTag_A::StaticStruct());

		EntityManager->Defer().AddElements<FTestTag_A>(Entity);

		TArray<UE::Mass::Debug::FBreakpoint>& Breakpoints = FMassDebugger::GetBreakpoints(*EntityManager);
		AITEST_TRUE("Should have at least one breakpoint", Breakpoints.Num() > 0);
		AITEST_TRUE("TagAdd breakpoint should fire for compile-time AddElements (Tag)", Breakpoints[0].HitCount > 0);

		EntityManager->Defer().CancelCommands();
		FMassDebugger::ClearAllBreakpoints();
		return true;
	}
};
IMPLEMENT_AI_INSTANT_TEST(FBreakpoint_AddElements_Tag, "System.Mass.Coverage.Breakpoint.AddElements_Tag");

//=============================================================================
// FMassCommandRemoveElements<T> (compile-time) — Fragment and Tag classes
//=============================================================================

struct FBreakpoint_RemoveElements_Fragment : FEntityTestBase
{
	virtual bool InstantTest() override
	{
		FInProgressTestScope Scope;
		CA_ASSUME(EntityManager);
		// Breakpoints fire at PushCommand time regardless of entity composition.
		const FMassEntityHandle Entity = EntityManager->CreateEntity(EmptyArchetype);

		SetupElementBreakpoint(*EntityManager,
			UE::Mass::Debug::FBreakpoint::ETriggerType::FragmentRemove,
			FTestFragment_Int::StaticStruct());

		EntityManager->Defer().RemoveElements<FTestFragment_Int>(Entity);

		TArray<UE::Mass::Debug::FBreakpoint>& Breakpoints = FMassDebugger::GetBreakpoints(*EntityManager);
		AITEST_TRUE("Should have at least one breakpoint", Breakpoints.Num() > 0);
		AITEST_TRUE("FragmentRemove breakpoint should fire for compile-time RemoveElements (Fragment)", Breakpoints[0].HitCount > 0);

		EntityManager->Defer().CancelCommands();
		FMassDebugger::ClearAllBreakpoints();
		return true;
	}
};
IMPLEMENT_AI_INSTANT_TEST(FBreakpoint_RemoveElements_Fragment, "System.Mass.Coverage.Breakpoint.RemoveElements_Fragment");

struct FBreakpoint_RemoveElements_Tag : FEntityTestBase
{
	virtual bool InstantTest() override
	{
		FInProgressTestScope Scope;
		CA_ASSUME(EntityManager);
		// Breakpoints fire at PushCommand time (EFilterType::None passes for any entity),
		// so the entity doesn't need to actually have the tag for the breakpoint to fire.
		const FMassEntityHandle Entity = EntityManager->CreateEntity(EmptyArchetype);

		SetupElementBreakpoint(*EntityManager,
			UE::Mass::Debug::FBreakpoint::ETriggerType::TagRemove,
			FTestTag_A::StaticStruct());

		EntityManager->Defer().RemoveTag<FTestTag_A>(Entity);

		TArray<UE::Mass::Debug::FBreakpoint>& Breakpoints = FMassDebugger::GetBreakpoints(*EntityManager);
		AITEST_TRUE("Should have at least one breakpoint", Breakpoints.Num() > 0);
		AITEST_TRUE("TagRemove breakpoint should fire for compile-time RemoveElements (Tag)", Breakpoints[0].HitCount > 0);

		EntityManager->Defer().CancelCommands();
		FMassDebugger::ClearAllBreakpoints();
		return true;
	}
};
IMPLEMENT_AI_INSTANT_TEST(FBreakpoint_RemoveElements_Tag, "System.Mass.Coverage.Breakpoint.RemoveElements_Tag");

//=============================================================================
// FMassCommandAddFragmentInstances<T> (compile-time, per-entity values)
//=============================================================================

struct FBreakpoint_AddFragmentInstances : FEntityTestBase
{
	virtual bool InstantTest() override
	{
		FInProgressTestScope Scope;
		CA_ASSUME(EntityManager);
		const FMassEntityHandle Entity = EntityManager->CreateEntity(EmptyArchetype);

		SetupElementBreakpoint(*EntityManager,
			UE::Mass::Debug::FBreakpoint::ETriggerType::FragmentAdd,
			FTestFragment_Int::StaticStruct());

		EntityManager->Defer().PushCommand<FMassCommandAddFragmentInstances>(Entity, FTestFragment_Int{42});

		TArray<UE::Mass::Debug::FBreakpoint>& Breakpoints = FMassDebugger::GetBreakpoints(*EntityManager);
		AITEST_TRUE("Should have at least one breakpoint", Breakpoints.Num() > 0);
		AITEST_TRUE("FragmentAdd breakpoint should fire for AddFragmentInstances", Breakpoints[0].HitCount > 0);

		EntityManager->Defer().CancelCommands();
		FMassDebugger::ClearAllBreakpoints();
		return true;
	}
};
IMPLEMENT_AI_INSTANT_TEST(FBreakpoint_AddFragmentInstances, "System.Mass.Coverage.Breakpoint.AddFragmentInstances");

struct FBreakpoint_AddFragmentInstances_Tag : FEntityTestBase
{
	virtual bool InstantTest() override
	{
		FInProgressTestScope Scope;
		CA_ASSUME(EntityManager);
		const FMassEntityHandle Entity = EntityManager->CreateEntity(EmptyArchetype);

		SetupElementBreakpoint(*EntityManager,
			UE::Mass::Debug::FBreakpoint::ETriggerType::TagAdd,
			FTestTag_A::StaticStruct());

		EntityManager->Defer().PushCommand<FMassCommandAddFragmentInstances>(Entity, FTestTag_A{});

		TArray<UE::Mass::Debug::FBreakpoint>& Breakpoints = FMassDebugger::GetBreakpoints(*EntityManager);
		AITEST_TRUE("Should have at least one breakpoint", Breakpoints.Num() > 0);
		AITEST_TRUE("TagAdd breakpoint should fire for AddFragmentInstances with tag", Breakpoints[0].HitCount > 0);

		EntityManager->Defer().CancelCommands();
		FMassDebugger::ClearAllBreakpoints();
		return true;
	}
};
IMPLEMENT_AI_INSTANT_TEST(FBreakpoint_AddFragmentInstances_Tag, "System.Mass.Coverage.Breakpoint.AddFragmentInstances_Tag");

//=============================================================================
// FMassCommandBuildEntity<T> (EntityCreate trigger)
//=============================================================================

struct FBreakpoint_BuildEntity : FEntityTestBase
{
	virtual bool InstantTest() override
	{
		FInProgressTestScope Scope;
		CA_ASSUME(EntityManager);
		const FMassEntityHandle Entity = EntityManager->ReserveEntity();

		SetupEntityLifecycleBreakpoint(*EntityManager, UE::Mass::Debug::FBreakpoint::ETriggerType::EntityCreate);

		EntityManager->Defer().PushCommand<FMassCommandBuildEntity>(Entity, FTestFragment_Int{7});

		TArray<UE::Mass::Debug::FBreakpoint>& Breakpoints = FMassDebugger::GetBreakpoints(*EntityManager);
		AITEST_TRUE("Should have at least one breakpoint", Breakpoints.Num() > 0);
		AITEST_TRUE("EntityCreate breakpoint should fire for BuildEntity", Breakpoints[0].HitCount > 0);

		EntityManager->Defer().CancelCommands();
		FMassDebugger::ClearAllBreakpoints();
		return true;
	}
};
IMPLEMENT_AI_INSTANT_TEST(FBreakpoint_BuildEntity, "System.Mass.Coverage.Breakpoint.BuildEntity");

//=============================================================================
// FMassCommandBuildEntityWithSharedFragments (EntityCreate + shared types)
//=============================================================================

struct FBreakpoint_BuildEntityWithSharedFragments_EntityCreate : FEntityTestBase
{
	virtual bool InstantTest() override
	{
		FInProgressTestScope Scope;
		CA_ASSUME(EntityManager);
		const FMassEntityHandle Entity = EntityManager->ReserveEntity();

		SetupEntityLifecycleBreakpoint(*EntityManager, UE::Mass::Debug::FBreakpoint::ETriggerType::EntityCreate);

		FMassArchetypeSharedFragmentValues SharedValues = MakeSharedValues_Int(99);
		EntityManager->Defer().PushCommand<FMassCommandBuildEntityWithSharedFragments>(
			Entity, MoveTemp(SharedValues), FTestFragment_Int{1});

		TArray<UE::Mass::Debug::FBreakpoint>& Breakpoints = FMassDebugger::GetBreakpoints(*EntityManager);
		AITEST_TRUE("Should have at least one breakpoint", Breakpoints.Num() > 0);
		AITEST_TRUE("EntityCreate breakpoint should fire for BuildEntityWithSharedFragments", Breakpoints[0].HitCount > 0);

		EntityManager->Defer().CancelCommands();
		FMassDebugger::ClearAllBreakpoints();
		return true;
	}
};
IMPLEMENT_AI_INSTANT_TEST(FBreakpoint_BuildEntityWithSharedFragments_EntityCreate,
	"System.Mass.Coverage.Breakpoint.BuildEntityWithSharedFragments_EntityCreate");

struct FBreakpoint_BuildEntityWithSharedFragments_SharedFragmentAdd : FEntityTestBase
{
	virtual bool InstantTest() override
	{
		FInProgressTestScope Scope;
		CA_ASSUME(EntityManager);
		const FMassEntityHandle Entity = EntityManager->ReserveEntity();

		// FragmentAdd breakpoint for the shared type fires via Super::Add() in the build command override
		SetupElementBreakpoint(*EntityManager,
			UE::Mass::Debug::FBreakpoint::ETriggerType::FragmentAdd,
			FTestSharedFragment_Int::StaticStruct());

		FMassArchetypeSharedFragmentValues SharedValues = MakeSharedValues_Int(99);
		EntityManager->Defer().PushCommand<FMassCommandBuildEntityWithSharedFragments>(
			Entity, MoveTemp(SharedValues), FTestFragment_Int{1});

		TArray<UE::Mass::Debug::FBreakpoint>& Breakpoints = FMassDebugger::GetBreakpoints(*EntityManager);
		AITEST_TRUE("Should have at least one breakpoint", Breakpoints.Num() > 0);
		AITEST_TRUE("FragmentAdd breakpoint should fire for shared type in BuildEntityWithSharedFragments", Breakpoints[0].HitCount > 0);

		EntityManager->Defer().CancelCommands();
		FMassDebugger::ClearAllBreakpoints();
		return true;
	}
};
IMPLEMENT_AI_INSTANT_TEST(FBreakpoint_BuildEntityWithSharedFragments_SharedFragmentAdd,
	"System.Mass.Coverage.Breakpoint.BuildEntityWithSharedFragments_SharedFragmentAdd");

//=============================================================================
// FMassCommandAddElementsWithSharedFragments — non-shared TTypes class
//=============================================================================

struct FBreakpoint_AddElementsWithSharedFragments_NonSharedType : FEntityTestBase
{
	virtual bool InstantTest() override
	{
		FInProgressTestScope Scope;
		CA_ASSUME(EntityManager);
		const FMassEntityHandle Entity = EntityManager->CreateEntity(EmptyArchetype);

		SetupElementBreakpoint(*EntityManager,
			UE::Mass::Debug::FBreakpoint::ETriggerType::FragmentAdd,
			FTestFragment_Float::StaticStruct());

		FMassArchetypeSharedFragmentValues SharedValues = MakeSharedValues_Int(5);
		EntityManager->Defer().PushCommand<FMassCommandAddElementsWithSharedFragments<FTestFragment_Float>>(
			Entity, MoveTemp(SharedValues));

		TArray<UE::Mass::Debug::FBreakpoint>& Breakpoints = FMassDebugger::GetBreakpoints(*EntityManager);
		AITEST_TRUE("Should have at least one breakpoint", Breakpoints.Num() > 0);
		AITEST_TRUE("FragmentAdd breakpoint should fire for non-shared TTypes in AddElementsWithSharedFragments", Breakpoints[0].HitCount > 0);

		EntityManager->Defer().CancelCommands();
		FMassDebugger::ClearAllBreakpoints();
		return true;
	}
};
IMPLEMENT_AI_INSTANT_TEST(FBreakpoint_AddElementsWithSharedFragments_NonSharedType,
	"System.Mass.Coverage.Breakpoint.AddElementsWithSharedFragments_NonSharedType");

struct FBreakpoint_AddElementsWithSharedFragments_SharedTypeHit : FEntityTestBase
{
	virtual bool InstantTest() override
	{
		FInProgressTestScope Scope;
		CA_ASSUME(EntityManager);
		const FMassEntityHandle Entity = EntityManager->CreateEntity(EmptyArchetype);

		SetupElementBreakpoint(*EntityManager,
			UE::Mass::Debug::FBreakpoint::ETriggerType::FragmentAdd,
			FTestSharedFragment_Int::StaticStruct());

		FMassArchetypeSharedFragmentValues SharedValues = MakeSharedValues_Int(7);
		EntityManager->Defer().PushCommand<FMassCommandAddElementsWithSharedFragments<FTestFragment_Float>>(
			Entity, MoveTemp(SharedValues));

		TArray<UE::Mass::Debug::FBreakpoint>& Breakpoints = FMassDebugger::GetBreakpoints(*EntityManager);
		AITEST_TRUE("Should have at least one breakpoint", Breakpoints.Num() > 0);
		AITEST_TRUE("FragmentAdd breakpoint should fire for shared fragment type in AddElementsWithSharedFragments", Breakpoints[0].HitCount > 0);

		EntityManager->Defer().CancelCommands();
		FMassDebugger::ClearAllBreakpoints();
		return true;
	}
};
IMPLEMENT_AI_INSTANT_TEST(FBreakpoint_AddElementsWithSharedFragments_SharedTypeHit,
	"System.Mass.Coverage.Breakpoint.AddElementsWithSharedFragments_SharedTypeHit");

//=============================================================================
// Shared fragment breakpoints: AddFragmentInstancesWithSharedFragments
//=============================================================================

struct FBreakpoint_AddFragmentInstancesWithSharedFragments_SharedTypeHit : FEntityTestBase
{
	virtual bool InstantTest() override
	{
		FInProgressTestScope Scope;
		CA_ASSUME(EntityManager);
		const FMassEntityHandle Entity = EntityManager->CreateEntity(EmptyArchetype);

		SetupElementBreakpoint(*EntityManager,
			UE::Mass::Debug::FBreakpoint::ETriggerType::FragmentAdd,
			FTestSharedFragment_Int::StaticStruct());

		FMassArchetypeSharedFragmentValues SharedValues = MakeSharedValues_Int(42);
		EntityManager->Defer().PushCommand<FMassCommandAddFragmentInstancesWithSharedFragments>(
			Entity, MoveTemp(SharedValues), FTestFragment_Float{1.f});

		TArray<UE::Mass::Debug::FBreakpoint>& Breakpoints = FMassDebugger::GetBreakpoints(*EntityManager);
		AITEST_TRUE("Should have at least one breakpoint", Breakpoints.Num() > 0);
		AITEST_TRUE("FragmentAdd breakpoint should fire for shared fragment type", Breakpoints[0].HitCount > 0);

		EntityManager->Defer().CancelCommands();
		FMassDebugger::ClearAllBreakpoints();
		return true;
	}
};
IMPLEMENT_AI_INSTANT_TEST(FBreakpoint_AddFragmentInstancesWithSharedFragments_SharedTypeHit,
	"System.Mass.Coverage.Breakpoint.AddFragmentInstancesWithSharedFragments_SharedTypeHit");

struct FBreakpoint_AddFragmentInstancesWithSharedFragments_ConstSharedTypeHit : FEntityTestBase
{
	virtual bool InstantTest() override
	{
		FInProgressTestScope Scope;
		CA_ASSUME(EntityManager);
		const FMassEntityHandle Entity = EntityManager->CreateEntity(EmptyArchetype);

		SetupElementBreakpoint(*EntityManager,
			UE::Mass::Debug::FBreakpoint::ETriggerType::FragmentAdd,
			FTestConstSharedFragment_Int::StaticStruct());

		FMassArchetypeSharedFragmentValues SharedValues = MakeSharedValues_ConstInt(99);
		EntityManager->Defer().PushCommand<FMassCommandAddFragmentInstancesWithSharedFragments>(
			Entity, MoveTemp(SharedValues), FTestFragment_Float{1.f});

		TArray<UE::Mass::Debug::FBreakpoint>& Breakpoints = FMassDebugger::GetBreakpoints(*EntityManager);
		AITEST_TRUE("Should have at least one breakpoint", Breakpoints.Num() > 0);
		AITEST_TRUE("FragmentAdd breakpoint should fire for const shared fragment type", Breakpoints[0].HitCount > 0);

		EntityManager->Defer().CancelCommands();
		FMassDebugger::ClearAllBreakpoints();
		return true;
	}
};
IMPLEMENT_AI_INSTANT_TEST(FBreakpoint_AddFragmentInstancesWithSharedFragments_ConstSharedTypeHit,
	"System.Mass.Coverage.Breakpoint.AddFragmentInstancesWithSharedFragments_ConstSharedTypeHit");

// Non-shared TTypes breakpoint also fires alongside shared fragment check.
struct FBreakpoint_AddFragmentInstancesWithSharedFragments_NonSharedTypeHit : FEntityTestBase
{
	virtual bool InstantTest() override
	{
		FInProgressTestScope Scope;
		CA_ASSUME(EntityManager);
		const FMassEntityHandle Entity = EntityManager->CreateEntity(EmptyArchetype);

		SetupElementBreakpoint(*EntityManager,
			UE::Mass::Debug::FBreakpoint::ETriggerType::FragmentAdd,
			FTestFragment_Float::StaticStruct());

		FMassArchetypeSharedFragmentValues SharedValues = MakeSharedValues_Int(42);
		EntityManager->Defer().PushCommand<FMassCommandAddFragmentInstancesWithSharedFragments>(
			Entity, MoveTemp(SharedValues), FTestFragment_Float{1.f});

		TArray<UE::Mass::Debug::FBreakpoint>& Breakpoints = FMassDebugger::GetBreakpoints(*EntityManager);
		AITEST_TRUE("Should have at least one breakpoint", Breakpoints.Num() > 0);
		AITEST_TRUE("FragmentAdd breakpoint should fire for non-shared TTypes fragment", Breakpoints[0].HitCount > 0);

		EntityManager->Defer().CancelCommands();
		FMassDebugger::ClearAllBreakpoints();
		return true;
	}
};
IMPLEMENT_AI_INSTANT_TEST(FBreakpoint_AddFragmentInstancesWithSharedFragments_NonSharedTypeHit,
	"System.Mass.Coverage.Breakpoint.AddFragmentInstancesWithSharedFragments_NonSharedTypeHit");

struct FBreakpoint_AddFragmentInstancesWithSharedFragments_TagTypeHit : FEntityTestBase
{
	virtual bool InstantTest() override
	{
		FInProgressTestScope Scope;
		CA_ASSUME(EntityManager);
		const FMassEntityHandle Entity = EntityManager->CreateEntity(EmptyArchetype);

		SetupElementBreakpoint(*EntityManager,
			UE::Mass::Debug::FBreakpoint::ETriggerType::TagAdd,
			FTestTag_A::StaticStruct());

		FMassArchetypeSharedFragmentValues SharedValues = MakeSharedValues_Int(42);
		EntityManager->Defer().PushCommand<FMassCommandAddFragmentInstancesWithSharedFragments>(
			Entity, MoveTemp(SharedValues), FTestTag_A{});

		TArray<UE::Mass::Debug::FBreakpoint>& Breakpoints = FMassDebugger::GetBreakpoints(*EntityManager);
		AITEST_TRUE("Should have at least one breakpoint", Breakpoints.Num() > 0);
		AITEST_TRUE("TagAdd breakpoint should fire for tag in TTypes", Breakpoints[0].HitCount > 0);

		EntityManager->Defer().CancelCommands();
		FMassDebugger::ClearAllBreakpoints();
		return true;
	}
};
IMPLEMENT_AI_INSTANT_TEST(FBreakpoint_AddFragmentInstancesWithSharedFragments_TagTypeHit,
	"System.Mass.Coverage.Breakpoint.AddFragmentInstancesWithSharedFragments_TagTypeHit");

//=============================================================================
// Shared fragment breakpoints: RemoveElements (shared/const-shared types)
//=============================================================================

struct FBreakpoint_RemoveElements_SharedFragment : FEntityTestBase
{
	virtual bool InstantTest() override
	{
		FInProgressTestScope Scope;
		CA_ASSUME(EntityManager);

		// Build an entity that has FTestSharedFragment_Int
		FMassArchetypeCompositionDescriptor Desc;
		Desc.Add<FTestFragment_Int>();
		Desc.Add<FTestSharedFragment_Int>();
		const FMassArchetypeHandle Archetype = EntityManager->CreateArchetype(Desc);

		FMassArchetypeSharedFragmentValues SharedValues = MakeSharedValues_Int(7);
		TArray<FMassEntityHandle> Entities;
		EntityManager->BatchCreateEntities(Archetype, SharedValues, 1, Entities);
		const FMassEntityHandle Entity = Entities[0];

		SetupElementBreakpoint(*EntityManager,
			UE::Mass::Debug::FBreakpoint::ETriggerType::FragmentRemove,
			FTestSharedFragment_Int::StaticStruct());

		EntityManager->Defer().PushCommand<FMassCommandRemoveElements<FTestSharedFragment_Int>>(Entity);

		TArray<UE::Mass::Debug::FBreakpoint>& Breakpoints = FMassDebugger::GetBreakpoints(*EntityManager);
		AITEST_TRUE("Should have at least one breakpoint", Breakpoints.Num() > 0);
		AITEST_TRUE("FragmentRemove breakpoint should fire for shared fragment type via RemoveElements", Breakpoints[0].HitCount > 0);

		EntityManager->Defer().CancelCommands();
		FMassDebugger::ClearAllBreakpoints();
		return true;
	}
};
IMPLEMENT_AI_INSTANT_TEST(FBreakpoint_RemoveElements_SharedFragment,
	"System.Mass.Coverage.Breakpoint.RemoveElements_SharedFragment");

struct FBreakpoint_RemoveElements_ConstSharedFragment : FEntityTestBase
{
	virtual bool InstantTest() override
	{
		FInProgressTestScope Scope;
		CA_ASSUME(EntityManager);

		// Build an entity that has FTestConstSharedFragment_Int
		FMassArchetypeCompositionDescriptor Desc;
		Desc.Add<FTestFragment_Int>();
		Desc.Add<FTestConstSharedFragment_Int>();
		const FMassArchetypeHandle Archetype = EntityManager->CreateArchetype(Desc);

		FMassArchetypeSharedFragmentValues SharedValues = MakeSharedValues_ConstInt(3);
		TArray<FMassEntityHandle> Entities;
		EntityManager->BatchCreateEntities(Archetype, SharedValues, 1, Entities);
		const FMassEntityHandle Entity = Entities[0];

		SetupElementBreakpoint(*EntityManager,
			UE::Mass::Debug::FBreakpoint::ETriggerType::FragmentRemove,
			FTestConstSharedFragment_Int::StaticStruct());

		EntityManager->Defer().PushCommand<FMassCommandRemoveElements<FTestConstSharedFragment_Int>>(Entity);

		TArray<UE::Mass::Debug::FBreakpoint>& Breakpoints = FMassDebugger::GetBreakpoints(*EntityManager);
		AITEST_TRUE("Should have at least one breakpoint", Breakpoints.Num() > 0);
		AITEST_TRUE("FragmentRemove breakpoint should fire for const shared fragment type via RemoveElements", Breakpoints[0].HitCount > 0);

		EntityManager->Defer().CancelCommands();
		FMassDebugger::ClearAllBreakpoints();
		return true;
	}
};
IMPLEMENT_AI_INSTANT_TEST(FBreakpoint_RemoveElements_ConstSharedFragment,
	"System.Mass.Coverage.Breakpoint.RemoveElements_ConstSharedFragment");

//=============================================================================
// Negative tests
//=============================================================================

struct FBreakpoint_NoBreakpointSet_NoHit : FEntityTestBase
{
	virtual bool InstantTest() override
	{
		FInProgressTestScope Scope;
		CA_ASSUME(EntityManager);
		const FMassEntityHandle Entity = EntityManager->CreateEntity(EmptyArchetype);

		// No breakpoints set — should not hit
		const bool bHit = UE::Mass::Debug::FBreakpoint::CheckElementAddBreakpoints(Entity, FTestFragment_Int::StaticStruct());
		AITEST_FALSE("No breakpoints set — should not hit", bHit);

		return true;
	}
};
IMPLEMENT_AI_INSTANT_TEST(FBreakpoint_NoBreakpointSet_NoHit, "System.Mass.Coverage.Breakpoint.NoBreakpointNoHit");

struct FBreakpoint_DisabledBreakpoint_IncrementsHitCount : FEntityTestBase
{
	virtual bool InstantTest() override
	{
		FInProgressTestScope Scope;
		CA_ASSUME(EntityManager);
		const FMassEntityHandle Entity = EntityManager->CreateEntity(EmptyArchetype);

		// Set a DISABLED breakpoint
		SetupElementBreakpoint(*EntityManager,
			UE::Mass::Debug::FBreakpoint::ETriggerType::FragmentAdd,
			FTestFragment_Int::StaticStruct(),
			/*bEnabled=*/false);

		const bool bHit = UE::Mass::Debug::FBreakpoint::CheckElementAddBreakpoints(Entity, FTestFragment_Int::StaticStruct());
		AITEST_FALSE("Disabled breakpoint should not trigger break", bHit);

		TArray<UE::Mass::Debug::FBreakpoint>& Breakpoints = FMassDebugger::GetBreakpoints(*EntityManager);
		AITEST_TRUE("Should have at least one breakpoint", Breakpoints.Num() > 0);
		AITEST_TRUE("HitCount should still increment even when disabled", Breakpoints[0].HitCount > 0);

		FMassDebugger::ClearAllBreakpoints();
		return true;
	}
};
IMPLEMENT_AI_INSTANT_TEST(FBreakpoint_DisabledBreakpoint_IncrementsHitCount, "System.Mass.Coverage.Breakpoint.DisabledIncrementsHitCount");

} // UE::Mass::Test::Coverage

UE_ENABLE_OPTIMIZATION_SHIP

#undef LOCTEXT_NAMESPACE

#endif // WITH_MASSENTITY_DEBUG
