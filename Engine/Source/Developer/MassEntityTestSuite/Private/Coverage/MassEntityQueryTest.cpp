// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AITestsCommon.h"
#include "MassEntityManager.h"
#include "MassEntityTestTypes.h"
#include "MassExecutionContext.h"
#include "MassEntityQuery.h"
#include "MassArchetypeTypes.h"

#define LOCTEXT_NAMESPACE "MassTest"

UE_DISABLE_OPTIMIZATION_SHIP

namespace UE::Mass::Test::Coverage
{
#if WITH_MASSENTITY_DEBUG
struct FQuery_ChunkFilter_Basic : FEntityTestBase
{
	virtual bool InstantTest() override
	{
		CA_ASSUME(EntityManager);

		// Create archetype with chunk fragment
		const UScriptStruct* Types[] = { FTestFragment_Int::StaticStruct(), FTestChunkFragment_Int::StaticStruct() };
		const FMassArchetypeHandle Archetype = EntityManager->CreateArchetype(MakeArrayView(Types));

		// Find how many entities fit per chunk, then create enough to span multiple chunks
		const int32 EntitiesPerChunk = EntityManager->DebugGetArchetypeEntitiesCountPerChunk(Archetype);
		const int32 NumChunks = 3;
		const int32 TotalEntities = EntitiesPerChunk * NumChunks;
		TArray<FMassEntityHandle> Entities;
		EntityManager->BatchCreateEntities(Archetype, TotalEntities, Entities);

		// Set up query with chunk filter
		FMassEntityQuery Query(EntityManager);
		Query.AddRequirement<FTestFragment_Int>(EMassFragmentAccess::ReadOnly);
		Query.AddChunkRequirement<FTestChunkFragment_Int>(EMassFragmentAccess::ReadWrite);

		// Set chunk fragment values to distinguish chunks — we'll write a value per chunk
		// First iteration: set chunk fragment values
		{
			int32 ChunkIndex = 0;
			FMassExecutionContext SetupContext(*EntityManager);
			Query.ForEachEntityChunk(SetupContext, [&ChunkIndex](FMassExecutionContext& Context)
			{
				FTestChunkFragment_Int& ChunkFrag = Context.GetMutableChunkFragment<FTestChunkFragment_Int>();
				ChunkFrag.Value = ChunkIndex;
				ChunkIndex++;
			});
		}

		// Now set chunk filter: only accept chunks where ChunkFragment value > 0
		const int32 Threshold = 0;
		Query.SetChunkFilter([Threshold](const FMassExecutionContext& Context) -> bool
		{
			const FTestChunkFragment_Int& ChunkFrag = Context.GetChunkFragment<FTestChunkFragment_Int>();
			return ChunkFrag.Value > Threshold;
		});

		AITEST_TRUE("HasChunkFilter returns true after SetChunkFilter", Query.HasChunkFilter());

		// Count entities visited with filter
		int32 FilteredEntityCount = 0;
		{
			FMassExecutionContext FilterContext(*EntityManager);
			Query.ForEachEntityChunk(FilterContext, [&FilteredEntityCount](FMassExecutionContext& Context)
			{
				FilteredEntityCount += Context.GetNumEntities();
			});
		}

		// Chunk 0 has Value=0 (filtered out), chunks 1 and 2 have Value>0 (kept)
		const int32 ExpectedEntities = EntitiesPerChunk * (NumChunks - 1);
		AITEST_EQUAL("Only entities in chunks passing filter were visited", FilteredEntityCount, ExpectedEntities);

		return true;
	}
};
IMPLEMENT_AI_INSTANT_TEST(FQuery_ChunkFilter_Basic, "System.Mass.Coverage.Query.ChunkFilter.Basic");

struct FQuery_ChunkFilter_Clear : FEntityTestBase
{
	virtual bool InstantTest() override
	{
		CA_ASSUME(EntityManager);

		const UScriptStruct* Types[] = { FTestFragment_Int::StaticStruct(), FTestChunkFragment_Int::StaticStruct() };
		const FMassArchetypeHandle Archetype = EntityManager->CreateArchetype(MakeArrayView(Types));

		const int32 EntitiesPerChunk = EntityManager->DebugGetArchetypeEntitiesCountPerChunk(Archetype);
		const int32 TotalEntities = EntitiesPerChunk * 2;
		TArray<FMassEntityHandle> Entities;
		EntityManager->BatchCreateEntities(Archetype, TotalEntities, Entities);

		FMassEntityQuery Query(EntityManager);
		Query.AddRequirement<FTestFragment_Int>(EMassFragmentAccess::ReadOnly);
		Query.AddChunkRequirement<FTestChunkFragment_Int>(EMassFragmentAccess::ReadWrite);

		// Set chunk 0 value to 0, chunk 1 value to 1
		{
			int32 ChunkIndex = 0;
			FMassExecutionContext SetupContext(*EntityManager);
			Query.ForEachEntityChunk(SetupContext, [&ChunkIndex](FMassExecutionContext& Context)
			{
				Context.GetMutableChunkFragment<FTestChunkFragment_Int>().Value = ChunkIndex++;
			});
		}

		AITEST_FALSE("No chunk filter initially", Query.HasChunkFilter());

		// Set filter to skip chunk 0
		Query.SetChunkFilter([](const FMassExecutionContext& Context) -> bool
		{
			return Context.GetChunkFragment<FTestChunkFragment_Int>().Value > 0;
		});
		AITEST_TRUE("Has chunk filter after set", Query.HasChunkFilter());

		int32 FilteredCount = 0;
		{
			FMassExecutionContext ExecContext(*EntityManager);
			Query.ForEachEntityChunk(ExecContext, [&FilteredCount](FMassExecutionContext& Context)
			{
				FilteredCount += Context.GetNumEntities();
			});
		}
		AITEST_EQUAL("Filtered count is one chunk", FilteredCount, EntitiesPerChunk);

		// Clear filter
		Query.ClearChunkFilter();
		AITEST_FALSE("No chunk filter after clear", Query.HasChunkFilter());

		int32 UnfilteredCount = 0;
		{
			FMassExecutionContext ExecContext(*EntityManager);
			Query.ForEachEntityChunk(ExecContext, [&UnfilteredCount](FMassExecutionContext& Context)
			{
				UnfilteredCount += Context.GetNumEntities();
			});
		}
		AITEST_EQUAL("Unfiltered count is all entities", UnfilteredCount, TotalEntities);

		return true;
	}
};
IMPLEMENT_AI_INSTANT_TEST(FQuery_ChunkFilter_Clear, "System.Mass.Coverage.Query.ChunkFilter.Clear");

struct FQuery_ChunkFilter_WithCollections : FEntityTestBase
{
	virtual bool InstantTest() override
	{
		CA_ASSUME(EntityManager);

		const UScriptStruct* Types[] = { FTestFragment_Int::StaticStruct(), FTestChunkFragment_Int::StaticStruct() };
		const FMassArchetypeHandle Archetype = EntityManager->CreateArchetype(MakeArrayView(Types));

		const int32 EntitiesPerChunk = EntityManager->DebugGetArchetypeEntitiesCountPerChunk(Archetype);
		const int32 TotalEntities = EntitiesPerChunk * 3;
		TArray<FMassEntityHandle> Entities;
		EntityManager->BatchCreateEntities(Archetype, TotalEntities, Entities);

		FMassEntityQuery Query(EntityManager);
		Query.AddRequirement<FTestFragment_Int>(EMassFragmentAccess::ReadOnly);
		Query.AddChunkRequirement<FTestChunkFragment_Int>(EMassFragmentAccess::ReadWrite);

		// Tag chunks with indices
		{
			int32 ChunkIndex = 0;
			FMassExecutionContext SetupContext(*EntityManager);
			Query.ForEachEntityChunk(SetupContext, [&ChunkIndex](FMassExecutionContext& Context)
			{
				Context.GetMutableChunkFragment<FTestChunkFragment_Int>().Value = ChunkIndex++;
			});
		}

		// Create a collection from a subset of entities (first 2 chunks)
		TArray<FMassEntityHandle> SubsetEntities(Entities.GetData(), EntitiesPerChunk * 2);
		FMassArchetypeEntityCollection Collection(Archetype, SubsetEntities, FMassArchetypeEntityCollection::NoDuplicates);

		// Set chunk filter to only accept chunk index > 0
		Query.SetChunkFilter([](const FMassExecutionContext& Context) -> bool
		{
			return Context.GetChunkFragment<FTestChunkFragment_Int>().Value > 0;
		});

		// Execute on collection with chunk filter — should only visit chunk 1 entities
		int32 VisitedCount = 0;
		{
			FMassExecutionContext ExecContext(*EntityManager);
			TArray<FMassArchetypeEntityCollection> Collections;
			Collections.Add(MoveTemp(Collection));
			Query.ForEachEntityChunkInCollections(MakeArrayView(Collections), ExecContext, [&VisitedCount](FMassExecutionContext& Context)
			{
				VisitedCount += Context.GetNumEntities();
			});
		}

		// Collection has chunks 0 and 1. Filter removes chunk 0. Only chunk 1 remains.
		AITEST_EQUAL("Only entities in collection AND passing chunk filter were visited", VisitedCount, EntitiesPerChunk);

		Query.ClearChunkFilter();
		return true;
	}
};
IMPLEMENT_AI_INSTANT_TEST(FQuery_ChunkFilter_WithCollections, "System.Mass.Coverage.Query.ChunkFilter.WithCollections");

// ---------------------------------------------------------------------------
// Entity filter tests (FMassQueryExecutionFilter::EntityFilter via TBitArray)
// ---------------------------------------------------------------------------

/** Entity filter: pass even-indexed entities only, verify count and fragment data consistency. */
struct FQuery_EntityFilter_Basic : FEntityTestBase
{
	virtual bool InstantTest() override
	{
		CA_ASSUME(EntityManager);

		const UScriptStruct* Types[] = { FTestFragment_Int::StaticStruct() };
		const FMassArchetypeHandle Archetype = EntityManager->CreateArchetype(MakeArrayView(Types));

		const int32 EntitiesPerChunk = EntityManager->DebugGetArchetypeEntitiesCountPerChunk(Archetype);
		const int32 TotalEntities = EntitiesPerChunk * 2;
		TArray<FMassEntityHandle> AllEntities;
		EntityManager->BatchCreateEntities(Archetype, TotalEntities, AllEntities);

		// Write a unique value per entity so we can verify fragment data is bound correctly
		FMassEntityQuery SetupQuery(EntityManager);
		SetupQuery.AddRequirement<FTestFragment_Int>(EMassFragmentAccess::ReadWrite);
		{
			FMassExecutionContext SetupCtx(*EntityManager);
			SetupQuery.ForEachEntityChunk(SetupCtx, [](FMassExecutionContext& Context)
			{
				TArrayView<FTestFragment_Int> Ints = Context.GetMutableFragmentView<FTestFragment_Int>();
				for (int32 EntityIdx = 0; EntityIdx < Context.GetNumEntities(); ++EntityIdx)
				{
					Ints[EntityIdx].Value = Context.GetEntity(EntityIdx).Index;
				}
			});
		}

		// Build passing set: even-indexed entities in AllEntities
		TSet<FMassEntityHandle> PassingSet;
		for (int32 EntityIdx = 0; EntityIdx < AllEntities.Num(); EntityIdx += 2)
		{
			PassingSet.Add(AllEntities[EntityIdx]);
		}

		FMassEntityQuery Query(EntityManager);
		Query.AddRequirement<FTestFragment_Int>(EMassFragmentAccess::ReadOnly);
		Query.SetEntityFilter([&PassingSet](TConstArrayView<FMassEntityHandle> Entities, FMassEntityFilterBitArray& OutPasses)
		{
			for (int32 EntityIdx = 0; EntityIdx < Entities.Num(); ++EntityIdx)
			{
				if (PassingSet.Contains(Entities[EntityIdx]))
				{
					OutPasses[EntityIdx] = true;
				}
			}
		});

		AITEST_TRUE("HasEntityFilter returns true after SetEntityFilter", Query.HasEntityFilter());

		int32 VisitedCount = 0;
		bool bFragmentsCorrect = true;
		{
			FMassExecutionContext Context(*EntityManager);
			Query.ForEachEntityChunk(Context, [&VisitedCount, &bFragmentsCorrect, &PassingSet](FMassExecutionContext& Ctx)
			{
				TConstArrayView<FTestFragment_Int> Ints = Ctx.GetFragmentView<FTestFragment_Int>();
				for (int32 EntityIdx = 0; EntityIdx < Ctx.GetNumEntities(); ++EntityIdx)
				{
					const FMassEntityHandle Entity = Ctx.GetEntity(EntityIdx);
					if (!PassingSet.Contains(Entity))
					{
						bFragmentsCorrect = false;
					}
					if (Ints[EntityIdx].Value != Entity.Index)
					{
						bFragmentsCorrect = false;
					}
					++VisitedCount;
				}
			});
		}

		AITEST_EQUAL("Visited count equals passing set size", VisitedCount, PassingSet.Num());
		AITEST_TRUE("All visited entities were in passing set with correct fragment data", bFragmentsCorrect);

		Query.ClearEntityFilter();
		AITEST_FALSE("HasEntityFilter returns false after ClearEntityFilter", Query.HasEntityFilter());
		return true;
	}
};
IMPLEMENT_AI_INSTANT_TEST(FQuery_EntityFilter_Basic, "System.Mass.Coverage.Query.EntityFilter.Basic");

/** Entity filter that rejects all entities - verify zero executions. */
struct FQuery_EntityFilter_RejectAll : FEntityTestBase
{
	virtual bool InstantTest() override
	{
		CA_ASSUME(EntityManager);

		const int32 EntitiesPerChunk = EntityManager->DebugGetArchetypeEntitiesCountPerChunk(FloatsArchetype);
		TArray<FMassEntityHandle> AllEntities;
		EntityManager->BatchCreateEntities(FloatsArchetype, EntitiesPerChunk, AllEntities);

		FMassEntityQuery Query(EntityManager);
		Query.AddRequirement<FTestFragment_Float>(EMassFragmentAccess::ReadOnly);
		// Filter sets no bits - all entities excluded
		Query.SetEntityFilter([](TConstArrayView<FMassEntityHandle>, FMassEntityFilterBitArray&) {});

		int32 VisitedCount = 0;
		{
			FMassExecutionContext Context(*EntityManager);
			Query.ForEachEntityChunk(Context, [&VisitedCount](FMassExecutionContext& Ctx)
			{
				VisitedCount += Ctx.GetNumEntities();
			});
		}

		AITEST_EQUAL("Zero entities visited when filter rejects all", VisitedCount, 0);

		Query.ClearEntityFilter();
		return true;
	}
};
IMPLEMENT_AI_INSTANT_TEST(FQuery_EntityFilter_RejectAll, "System.Mass.Coverage.Query.EntityFilter.RejectAll");

/** Entity filter that accepts all entities - verify same count as unfiltered. */
struct FQuery_EntityFilter_AcceptAll : FEntityTestBase
{
	virtual bool InstantTest() override
	{
		CA_ASSUME(EntityManager);

		const int32 EntitiesPerChunk = EntityManager->DebugGetArchetypeEntitiesCountPerChunk(FloatsArchetype);
		const int32 TotalEntities = EntitiesPerChunk * 3;
		TArray<FMassEntityHandle> AllEntities;
		EntityManager->BatchCreateEntities(FloatsArchetype, TotalEntities, AllEntities);

		FMassEntityQuery Query(EntityManager);
		Query.AddRequirement<FTestFragment_Float>(EMassFragmentAccess::ReadOnly);

		// Unfiltered count
		int32 UnfilteredCount = 0;
		{
			FMassExecutionContext Context(*EntityManager);
			Query.ForEachEntityChunk(Context, [&UnfilteredCount](FMassExecutionContext& Ctx)
			{
				UnfilteredCount += Ctx.GetNumEntities();
			});
		}

		// Filtered with all-pass: set every bit
		Query.SetEntityFilter([](TConstArrayView<FMassEntityHandle> Entities, FMassEntityFilterBitArray& OutPasses)
		{
			for (int32 EntityIdx = 0; EntityIdx < Entities.Num(); ++EntityIdx)
			{
				OutPasses[EntityIdx] = true;
			}
		});

		int32 FilteredCount = 0;
		{
			FMassExecutionContext Context(*EntityManager);
			Query.ForEachEntityChunk(Context, [&FilteredCount](FMassExecutionContext& Ctx)
			{
				FilteredCount += Ctx.GetNumEntities();
			});
		}

		AITEST_EQUAL("Filtered accept-all count matches unfiltered", FilteredCount, UnfilteredCount);
		AITEST_EQUAL("Count matches total entities", FilteredCount, TotalEntities);

		Query.ClearEntityFilter();
		return true;
	}
};
IMPLEMENT_AI_INSTANT_TEST(FQuery_EntityFilter_AcceptAll, "System.Mass.Coverage.Query.EntityFilter.AcceptAll");

/** Non-contiguous passing entities produce correct sub-range callback count. */
struct FQuery_EntityFilter_SubRanges : FEntityTestBase
{
	virtual bool InstantTest() override
	{
		CA_ASSUME(EntityManager);

		const UScriptStruct* Types[] = { FTestFragment_Int::StaticStruct() };
		const FMassArchetypeHandle Archetype = EntityManager->CreateArchetype(MakeArrayView(Types));

		const int32 EntitiesPerChunk = EntityManager->DebugGetArchetypeEntitiesCountPerChunk(Archetype);
		AITEST_TRUE("Test requires at least 10 entities per chunk", EntitiesPerChunk >= 10);

		TArray<FMassEntityHandle> AllEntities;
		EntityManager->BatchCreateEntities(Archetype, 10, AllEntities);

		// Pass entities at creation indices {0,1,2, 6,7, 9} - three contiguous sub-ranges
		TSet<FMassEntityHandle> PassingSet;
		for (int32 Idx : {0, 1, 2, 6, 7, 9})
		{
			PassingSet.Add(AllEntities[Idx]);
		}

		FMassEntityQuery Query(EntityManager);
		Query.AddRequirement<FTestFragment_Int>(EMassFragmentAccess::ReadOnly);
		Query.SetEntityFilter([&PassingSet](TConstArrayView<FMassEntityHandle> Entities, FMassEntityFilterBitArray& OutPasses)
		{
			for (int32 EntityIdx = 0; EntityIdx < Entities.Num(); ++EntityIdx)
			{
				if (PassingSet.Contains(Entities[EntityIdx]))
				{
					OutPasses[EntityIdx] = true;
				}
			}
		});

		int32 InvocationCount = 0;
		int32 TotalVisited = 0;
		{
			FMassExecutionContext Context(*EntityManager);
			Query.ForEachEntityChunk(Context, [&InvocationCount, &TotalVisited](FMassExecutionContext& Ctx)
			{
				++InvocationCount;
				TotalVisited += Ctx.GetNumEntities();
			});
		}

		AITEST_EQUAL("Total passing entities visited", TotalVisited, 6);
		AITEST_EQUAL("Three contiguous sub-ranges produce three callback invocations", InvocationCount, 3);

		Query.ClearEntityFilter();
		return true;
	}
};
IMPLEMENT_AI_INSTANT_TEST(FQuery_EntityFilter_SubRanges, "System.Mass.Coverage.Query.EntityFilter.SubRanges");

/** Entity filter with a run spanning the TBitArray word boundary (bit 31-32).
 *  Verifies that the word scanner correctly extends runs across words instead of splitting them. */
struct FQuery_EntityFilter_WordBoundary : FEntityTestBase
{
	virtual bool InstantTest() override
	{
		CA_ASSUME(EntityManager);

		const UScriptStruct* Types[] = { FTestFragment_Int::StaticStruct() };
		const FMassArchetypeHandle Archetype = EntityManager->CreateArchetype(MakeArrayView(Types));

		const int32 EntitiesPerChunk = EntityManager->DebugGetArchetypeEntitiesCountPerChunk(Archetype);
		AITEST_TRUE("Test requires at least 40 entities per chunk", EntitiesPerChunk >= 40);

		TArray<FMassEntityHandle> AllEntities;
		EntityManager->BatchCreateEntities(Archetype, 40, AllEntities);

		// Pass entities at indices 30-33: a run of 4 that spans the word boundary (word 0 bits 30-31, word 1 bits 0-1)
		TSet<FMassEntityHandle> PassingSet;
		for (int32 Idx = 30; Idx <= 33; ++Idx)
		{
			PassingSet.Add(AllEntities[Idx]);
		}

		FMassEntityQuery Query(EntityManager);
		Query.AddRequirement<FTestFragment_Int>(EMassFragmentAccess::ReadOnly);
		Query.SetEntityFilter([&PassingSet](TConstArrayView<FMassEntityHandle> Entities, FMassEntityFilterBitArray& OutPasses)
		{
			for (int32 EntityIdx = 0; EntityIdx < Entities.Num(); ++EntityIdx)
			{
				if (PassingSet.Contains(Entities[EntityIdx]))
				{
					OutPasses[EntityIdx] = true;
				}
			}
		});

		int32 InvocationCount = 0;
		int32 TotalVisited = 0;
		{
			FMassExecutionContext Context(*EntityManager);
			Query.ForEachEntityChunk(Context, [&InvocationCount, &TotalVisited](FMassExecutionContext& Ctx)
			{
				++InvocationCount;
				TotalVisited += Ctx.GetNumEntities();
			});
		}

		AITEST_EQUAL("Total passing entities", TotalVisited, 4);
		AITEST_EQUAL("Cross-word run produces a single callback invocation", InvocationCount, 1);

		Query.ClearEntityFilter();
		return true;
	}
};
IMPLEMENT_AI_INSTANT_TEST(FQuery_EntityFilter_WordBoundary, "System.Mass.Coverage.Query.EntityFilter.WordBoundary");

/** Combined ChunkCondition + EntityFilter - chunk rejection prevents entity filter invocation. */
struct FQuery_EntityFilter_WithChunkFilter : FEntityTestBase
{
	virtual bool InstantTest() override
	{
		CA_ASSUME(EntityManager);

		const UScriptStruct* Types[] = { FTestFragment_Int::StaticStruct(), FTestChunkFragment_Int::StaticStruct() };
		const FMassArchetypeHandle Archetype = EntityManager->CreateArchetype(MakeArrayView(Types));

		const int32 EntitiesPerChunk = EntityManager->DebugGetArchetypeEntitiesCountPerChunk(Archetype);
		const int32 TotalEntities = EntitiesPerChunk * 2;
		TArray<FMassEntityHandle> AllEntities;
		EntityManager->BatchCreateEntities(Archetype, TotalEntities, AllEntities);

		FMassEntityQuery Query(EntityManager);
		Query.AddRequirement<FTestFragment_Int>(EMassFragmentAccess::ReadOnly);
		Query.AddChunkRequirement<FTestChunkFragment_Int>(EMassFragmentAccess::ReadWrite);

		// Set chunk 0 value=0, chunk 1 value=1
		{
			int32 ChunkIdx = 0;
			FMassExecutionContext SetupCtx(*EntityManager);
			Query.ForEachEntityChunk(SetupCtx, [&ChunkIdx](FMassExecutionContext& Ctx)
			{
				Ctx.GetMutableChunkFragment<FTestChunkFragment_Int>().Value = ChunkIdx++;
			});
		}

		// Chunk filter: reject chunk 0 (Value==0)
		Query.SetChunkFilter([](const FMassExecutionContext& Ctx) -> bool
		{
			return Ctx.GetChunkFragment<FTestChunkFragment_Int>().Value > 0;
		});

		// Entity filter: accept all (set every bit). Count invocations to verify it is NOT called for rejected chunks.
		int32 EntityFilterCallCount = 0;
		Query.SetEntityFilter([&EntityFilterCallCount](TConstArrayView<FMassEntityHandle> Entities, FMassEntityFilterBitArray& OutPasses)
		{
			++EntityFilterCallCount;
			for (int32 EntityIdx = 0; EntityIdx < Entities.Num(); ++EntityIdx)
			{
				OutPasses[EntityIdx] = true;
			}
		});

		int32 VisitedCount = 0;
		{
			FMassExecutionContext Context(*EntityManager);
			Query.ForEachEntityChunk(Context, [&VisitedCount](FMassExecutionContext& Ctx)
			{
				VisitedCount += Ctx.GetNumEntities();
			});
		}

		// Only chunk 1 passes chunk filter. Entity filter accepts all within that chunk.
		AITEST_EQUAL("Only chunk-1 entities visited", VisitedCount, EntitiesPerChunk);
		AITEST_EQUAL("Entity filter called only once (for the passing chunk)", EntityFilterCallCount, 1);

		Query.ClearChunkFilter();
		Query.ClearEntityFilter();
		return true;
	}
};
IMPLEMENT_AI_INSTANT_TEST(FQuery_EntityFilter_WithChunkFilter, "System.Mass.Coverage.Query.EntityFilter.WithChunkFilter");

/** Single entity passing - boundary case for the TBitArray word scanning. */
struct FQuery_EntityFilter_SingleEntity : FEntityTestBase
{
	virtual bool InstantTest() override
	{
		CA_ASSUME(EntityManager);

		TArray<FMassEntityHandle> AllEntities;
		EntityManager->BatchCreateEntities(FloatsArchetype, 1, AllEntities);

		FMassEntityQuery Query(EntityManager);
		Query.AddRequirement<FTestFragment_Float>(EMassFragmentAccess::ReadOnly);

		// Accept the single entity
		Query.SetEntityFilter([](TConstArrayView<FMassEntityHandle>, FMassEntityFilterBitArray& OutPasses)
		{
			OutPasses[0] = true;
		});

		int32 VisitedCount = 0;
		{
			FMassExecutionContext Context(*EntityManager);
			Query.ForEachEntityChunk(Context, [&VisitedCount](FMassExecutionContext& Ctx)
			{
				VisitedCount += Ctx.GetNumEntities();
			});
		}

		AITEST_EQUAL("Single entity visited", VisitedCount, 1);

		Query.ClearEntityFilter();
		return true;
	}
};
IMPLEMENT_AI_INSTANT_TEST(FQuery_EntityFilter_SingleEntity, "System.Mass.Coverage.Query.EntityFilter.SingleEntity");

#endif // WITH_MASSENTITY_DEBUG
} // UE::Mass::Test::Coverage

UE_ENABLE_OPTIMIZATION_SHIP

#undef LOCTEXT_NAMESPACE
