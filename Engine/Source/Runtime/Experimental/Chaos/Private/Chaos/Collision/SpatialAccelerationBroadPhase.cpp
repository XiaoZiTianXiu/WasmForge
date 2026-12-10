// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#include "Chaos/Collision/SpatialAccelerationBroadPhase.h"
#include "Algo/StableSort.h"
#include "Chaos/ImplicitObjectUnion.h"
#include "ChaosLog.h"
#include "Misc/MemStack.h"

namespace Chaos
{
	namespace CVars
	{
		int32 NumWorkerCollisionFactor = 2;
		FAutoConsoleVariableRef CVarNumWorkerCollisionFactor(TEXT("p.Chaos.NumWorkerCollisionFactor"), NumWorkerCollisionFactor, TEXT("Set the number of tasks created for collision detection per worker."));

		// midphase balance: the narrow phase's straggler is one particle with many expensive
		// midphases (a body with many shapes against static geometry made of many boxes can own over a hundred Generic midphases),
		// all in the context that owns the particle, so one collision task runs much longer than the others. With this on, each
		// assignment task moves its midphases whose estimated cost is at least ChaosMidPhaseBalanceHeavyCost to a side list, and
		// before the process tasks start, those midphases are dealt longest first to the context with the least estimated work.
		// The estimate is deterministic (the midphase's type and the constraints it kept active in its last update), so the
		// assignment is a function of the simulation state. Each midphase still runs exactly once with the same inputs; in a
		// deterministic solver (p.Chaos.Solver.Deterministic) the new constraints are sorted afterwards, so results are unchanged;
		// otherwise only the order in which new constraints are gathered changes. 0 = off (the 5.8.3 behaviour).
		int32 ChaosMidPhaseBalance = 0;
		FAutoConsoleVariableRef CVarChaosMidPhaseBalance(TEXT("p.Chaos.BroadPhase.MidPhaseBalance"), ChaosMidPhaseBalance,
			TEXT("1 = deal the expensive midphases (estimated cost >= p.Chaos.BroadPhase.MidPhaseBalanceHeavyCost) to the least loaded collision contexts before the narrow phase; 0 = off. Trades a small scheduling cost per step for a shorter narrow phase when a few bodies own most of the expensive midphases; without p.Chaos.Solver.Deterministic the order of new constraints changes."));
		int32 ChaosMidPhaseBalanceHeavyCost = 16;
		FAutoConsoleVariableRef CVarChaosMidPhaseBalanceHeavyCost(TEXT("p.Chaos.BroadPhase.MidPhaseBalanceHeavyCost"), ChaosMidPhaseBalanceHeavyCost,
			TEXT("The estimated cost at and above which a midphase is balanced (1 + 2 x its active constraints, + p.Chaos.BroadPhase.MidPhaseBalanceGenericCost for a Generic midphase)."));
		// serial constraint merge: without determinism the new constraints of the collision contexts are merged by a binary
		// tree of tasks that only append pointer arrays (log2(contexts) dependent task waves of dispatch latency); 1 = append them
		// serially after one wait, in the same order (exact). 0 = the 5.8.3 tree.
		int32 ChaosSerialConstraintMerge = 0;
		FAutoConsoleVariableRef CVarChaosSerialConstraintMerge(TEXT("p.Chaos.BroadPhase.SerialConstraintMerge"), ChaosSerialConstraintMerge,
			TEXT("1 = merge the collision contexts' new constraints serially after one wait (same order, exact); 0 = the task tree (default)."));
		int32 ChaosMidPhaseBalanceGenericCost = 16;
		FAutoConsoleVariableRef CVarChaosMidPhaseBalanceGenericCost(TEXT("p.Chaos.BroadPhase.MidPhaseBalanceGenericCost"), ChaosMidPhaseBalanceGenericCost,
			TEXT("The estimated cost added for a Generic midphase (BVH, union or mesh shapes)."));

		// slow collision task census: a collision-detection task (one broad-phase context's
		// midphases and narrow phase) that takes at least this many milliseconds logs a census line: its midphase count, its
		// longest midphase (type, both particles' leaf and midphase counts) and the particle with the most time over its midphases
		// in the task. It names the narrow-phase straggler: one pair with many leaf pairs, or one particle with many pairs.
		// 0 = off. Timing and logging only: what is simulated does not change.
		FRealSingle ChaosMidPhaseCensusMs = 0.0f;
		FAutoConsoleVariableRef CVarChaosMidPhaseCensusMs(TEXT("p.Chaos.Collision.MidPhaseCensusMs"), ChaosMidPhaseCensusMs,
			TEXT("Diagnostic: log a census of every collision task that takes at least this many ms (0 = off)."));

		// ordered sub-chunks: the narrow phase runs one task per collision context, so a context with more or heavier
		// midphases than the others is the straggler of the step. With this on, after the assignment tasks (and the midphase balance deal), the
		// midphases of every context are cut into ordered sub-chunks (runs of one context's midphases, cut by estimated cost); the
		// calling thread and helper tasks claim them through an atomic counter, the costliest first. Each sub-chunk's new constraints
		// are recorded as a range of the list of the allocator that ran it and are appended to their context's list in sub-chunk
		// order, so every context ends with the list (and so the gather) it has with 0: exact. Each midphase still runs once, with
		// the same inputs. 0 = one task per context (the 5.8.3 behaviour).
		int32 ChaosOrderedSubChunks = 0;
		FAutoConsoleVariableRef CVarChaosOrderedSubChunks(TEXT("p.Chaos.Collision.OrderedSubChunks"), ChaosOrderedSubChunks,
			TEXT("1 = the narrow phase runs as ordered sub-chunks of the contexts' midphases, claimed costliest first by the calling thread and helper tasks, each sub-chunk's new constraints appended to its context in sub-chunk order (the same lists and gather as 0: exact); 0 = one task per context (default)."));
		int32 ChaosOrderedSubChunksPerThread = 4;
		FAutoConsoleVariableRef CVarChaosOrderedSubChunksPerThread(TEXT("p.Chaos.Collision.OrderedSubChunks.PerThread"), ChaosOrderedSubChunksPerThread,
			TEXT("The target number of sub-chunks per participating thread (the cut cost is the total estimated cost over threads x this). Scheduling only."));
		int32 ChaosOrderedSubChunksHelpers = 0;
		FAutoConsoleVariableRef CVarChaosOrderedSubChunksHelpers(TEXT("p.Chaos.Collision.OrderedSubChunks.Helpers"), ChaosOrderedSubChunksHelpers,
			TEXT("Helper tasks beside the calling thread (0 = the task workers; at most the collision contexts minus one). Scheduling only."));
		int32 ChaosOrderedSubChunksMeshCost = 64;
		FAutoConsoleVariableRef CVarChaosOrderedSubChunksMeshCost(TEXT("p.Chaos.Collision.OrderedSubChunks.MeshCost"), ChaosOrderedSubChunksMeshCost,
			TEXT("The estimated cost added for a midphase with a height field or triangle mesh particle (claim order and cuts only; the midphase balance estimate is unchanged)."));
	}

	namespace
	{
		// midphase balance: a deterministic estimate of a midphase's narrow-phase work.
		int32 EstimateMidPhaseCost(const FParticlePairMidPhase* MidPhase)
		{
			const int32 TypeCost = (MidPhase->GetMidPhaseType() == EParticlePairMidPhaseType::Generic) ? CVars::ChaosMidPhaseBalanceGenericCost : 0;
			return 1 + 2 * FMath::Max(0, MidPhase->GetNumActiveConstraints()) + TypeCost;
		}

		// ordered sub-chunks: the sub-chunk estimate (scheduling only): the midphase balance estimate, plus p.Chaos.Collision.OrderedSubChunks.MeshCost
		// when either particle is a height field or a triangle mesh (a convex against a height field is one ShapePair midphase that
		// the midphase balance estimate rates as cheap).
		bool IsMeshParticle(const FGeometryParticleHandle* Particle)
		{
			if (Particle == nullptr)
			{
				return false;
			}
			const FImplicitObject* Geometry = Particle->GetGeometry();
			return (Geometry != nullptr) && Geometry->IsUnderlyingMesh();
		}

		int32 EstimateSubChunkCost(const FParticlePairMidPhase* MidPhase, const int32 BaseCost)
		{
			const bool bMesh = IsMeshParticle(MidPhase->GetParticle0()) || IsMeshParticle(MidPhase->GetParticle1());
			return BaseCost + (bMesh ? FMath::Max(0, CVars::ChaosOrderedSubChunksMeshCost) : 0);
		}

		bool UseOrderedSubChunks()
		{
			return !bSingleWorkerPhysics && (CVars::ChaosOrderedSubChunks > 0);
		}
	}

	namespace Private
	{
		static int32 CensusNumLeaves(const FGeometryParticleHandle* Particle)
		{
			if (Particle == nullptr)
			{
				return 0;
			}
			const FImplicitObject* Geometry = Particle->GetGeometry();
			if (Geometry == nullptr)
			{
				return 0;
			}
			if (const FImplicitObjectUnion* Union = Geometry->template AsA<FImplicitObjectUnion>())
			{
				return Union->GetNumLeafObjects();
			}
			return 1;
		}

		static int32 CensusParticleId(const FGeometryParticleHandle* Particle)
		{
			if (Particle == nullptr)
			{
				return INDEX_NONE;
			}
			return (Particle->ParticleID().LocalID != INDEX_NONE) ? Particle->ParticleID().LocalID : Particle->ParticleID().GlobalID;
		}

		static int32 CensusNumPairs(const FGeometryParticleHandle* Particle)
		{
			return (Particle != nullptr) ? const_cast<FGeometryParticleHandle*>(Particle)->ParticleCollisions().Num() : 0;
		}

		// One census line for a slow collision task
		static void LogMidPhaseCensus(const TArrayView<FParticlePairMidPhase* const> MidPhases, const TArrayView<const uint64> Cycles, const double TaskMs)
		{
			const int32 Num = MidPhases.Num();
			int32 TopIndex = INDEX_NONE;
			uint64 TopCycles = 0;
			uint64 SumCycles = 0;
			TMap<const FGeometryParticleHandle*, TPair<uint64, int32>> ByParticle;
			ByParticle.Reserve(2 * Num);
			for (int32 Index = 0; Index < Num; ++Index)
			{
				const uint64 MidPhaseCycles = Cycles[Index];
				SumCycles += MidPhaseCycles;
				if (MidPhaseCycles > TopCycles)
				{
					TopCycles = MidPhaseCycles;
					TopIndex = Index;
				}
				const FParticlePairMidPhase* MidPhase = MidPhases[Index];
				const FGeometryParticleHandle* Pair[2] = { MidPhase->GetParticle0(), MidPhase->GetParticle1() };
				for (const FGeometryParticleHandle* Particle : Pair)
				{
					if (Particle != nullptr)
					{
						TPair<uint64, int32>& Entry = ByParticle.FindOrAdd(Particle, TPair<uint64, int32>(0, 0));
						Entry.Key += MidPhaseCycles;
						Entry.Value += 1;
					}
				}
			}
			const FGeometryParticleHandle* TopParticle = nullptr;
			TPair<uint64, int32> TopParticleEntry(0, 0);
			for (const TPair<const FGeometryParticleHandle*, TPair<uint64, int32>>& KVP : ByParticle)
			{
				if (KVP.Value.Key > TopParticleEntry.Key)
				{
					TopParticle = KVP.Key;
					TopParticleEntry = KVP.Value;
				}
			}
			const FParticlePairMidPhase* TopMidPhase = (TopIndex != INDEX_NONE) ? MidPhases[TopIndex] : nullptr;
			const FGeometryParticleHandle* P0 = (TopMidPhase != nullptr) ? TopMidPhase->GetParticle0() : nullptr;
			const FGeometryParticleHandle* P1 = (TopMidPhase != nullptr) ? TopMidPhase->GetParticle1() : nullptr;
			UE_LOG(LogChaosGeneral, Log, TEXT("MidPhaseCensus task_ms=%.3f midphases_ms=%.3f midphases=%d top_ms=%.3f top_type=%d top_leaves=%d,%d top_pairs=%d,%d top_ids=%d,%d top_particle_ms=%.3f top_particle_midphases=%d top_particle_leaves=%d top_particle_pairs=%d top_particle_id=%d"),
				TaskMs, FPlatformTime::ToMilliseconds64(SumCycles), Num, FPlatformTime::ToMilliseconds64(TopCycles),
				(TopMidPhase != nullptr) ? int32(TopMidPhase->GetMidPhaseType()) : -1,
				CensusNumLeaves(P0), CensusNumLeaves(P1), CensusNumPairs(P0), CensusNumPairs(P1),
				CensusParticleId(P0), CensusParticleId(P1),
				FPlatformTime::ToMilliseconds64(TopParticleEntry.Key), TopParticleEntry.Value,
				CensusNumLeaves(TopParticle), CensusNumPairs(TopParticle), CensusParticleId(TopParticle));
		}
	}

	const TArray<UE::Tasks::FTask>& FSpatialAccelerationBroadPhase::GetBroadToNarrowTasks() const
	{
		return BroadToNarrowTasks;
	}

	void FSpatialAccelerationBroadPhase::ProduceOverlaps(
		FReal Dt,
		Private::FCollisionConstraintAllocator* Allocator,
		const FCollisionDetectorSettings& Settings,
		IResimCacheBase* ResimCache)
	{
		SCOPE_CYCLE_COUNTER(STAT_Collisions_BroadPhase);
		CSV_SCOPED_TIMING_STAT(PhysicsVerbose, DetectCollisions_BroadPhase);

		if (!ensure(SpatialAcceleration))
		{
			// Must call SetSpatialAcceleration
			return;
		}

		bNeedsResim = ResimCache && ResimCache->IsResimming();

		// Reset stats
		NumBroadPhasePairs = 0;
		NumMidPhases = 0;

		{
			SCOPE_CYCLE_COUNTER(STAT_Collisions_SpatialBroadPhase);

			if (const auto AABBTree = SpatialAcceleration->template As<TAABBTree<FAccelerationStructureHandle, TAABBTreeLeafArray<FAccelerationStructureHandle>>>())
			{
				ProduceOverlaps(Dt, *AABBTree, Allocator, Settings, ResimCache);
			}
			else if (const auto BV = SpatialAcceleration->template As<TBoundingVolume<FAccelerationStructureHandle>>())
			{
				ProduceOverlaps(Dt, *BV, Allocator, Settings, ResimCache);
			}
			else if (const auto AABBTreeBV = SpatialAcceleration->template As<TAABBTree<FAccelerationStructureHandle, TBoundingVolume<FAccelerationStructureHandle>>>())
			{
				ProduceOverlaps(Dt, *AABBTreeBV, Allocator, Settings, ResimCache);
			}
			else if (const auto Collection = SpatialAcceleration->template As<ISpatialAccelerationCollection<FAccelerationStructureHandle, FReal, 3>>())
			{
				Collection->PBDComputeConstraintsLowLevel(Dt, *this, Allocator, Settings, ResimCache);
			}
			else
			{
				check(false);  //question: do we want to support a dynamic dispatch version?
			}
		}
		{
			FChaosVDContextWrapper CVDContext;
			CVD_GET_WRAPPED_CURRENT_CONTEXT(CVDContext);

			const int32 NumContextTask = PendingTasks.Num();
			check(NumContextTask <= NumActiveBroadphaseContexts);
			// If bSingleWorkerPhysics is true, NumActiveBroadphaseContexts shouldn't bigger than 1
			check(!bSingleWorkerPhysics || NumActiveBroadphaseContexts <= 1);
			// If bSingleWorkerPhysics is true, PendingTasks should be empty
			check(!bSingleWorkerPhysics || PendingTasks.IsEmpty());
			// One read of the switch for this step's AssignMidPhases and ProduceCollisions
			bMidPhaseBalanceThisStep = CVars::ChaosMidPhaseBalance > 0;
			if (bSingleWorkerPhysics)
			{
				AssignMidPhases(BroadphaseContexts[0]);
			}
			else
			{
				BroadToNarrowTasks.Reset();
				for (int32 ContextIndex = 0; ContextIndex < NumContextTask; ContextIndex++)
				{
					Private::FBroadPhaseContext& BroadPhaseContext = BroadphaseContexts[ContextIndex];

					UE::Tasks::FTask PendingTask = UE::Tasks::Launch(UE_SOURCE_LOCATION, [this, &BroadPhaseContext, CVDContext]()
						{
							CVD_SCOPE_CONTEXT(CVDContext.Context);
							AssignMidPhases(BroadPhaseContext);
						}, PendingTasks[ContextIndex]);
					BroadToNarrowTasks.Add(PendingTask);
				}
			}
		}

		// Run some error checks in non-shipping builds
		// NOTE: This must come after MidPhase assignment for now because that's where the filter is applied
		CheckOverlapResults();
	}

	void FSpatialAccelerationBroadPhase::ProduceCollisions(FReal Dt)
	{
		FChaosVDContextWrapper CVDContext;
		CVD_GET_WRAPPED_CURRENT_CONTEXT(CVDContext);

		// The broadphase overlaps probably resulted in a very different number of MidPhases 
		// (overlaps) on each thread. Redistribute the MidPhases so that we get more even 
		// processing. NOTE: This does not take into account that some MidPhases may be expensive. 
		// For that we would need to queue and redistribute the NarrowPhases, but currently each
		// MidPhase runs the NarrowPhase in ProcessMidPhase
		RedistributeMidPhasesInContexts();
		const int32 NumContextTask = PendingTasks.Num();
		if (!bSingleWorkerPhysics && bMidPhaseBalanceThisStep)
		{
			// midphase balance: every assignment task must be done before its midphases can move. With a single context task the
			// deal still runs (it hands every set-aside midphase back to context 0): AssignMidPhases set them aside whenever the
			// switch is on, so skipping the deal there dropped the expensive midphases' contacts.
			UE::Tasks::Wait(BroadToNarrowTasks);
			BalanceHeavyMidPhases(NumContextTask);
		}
		PendingTasks.Reset();
		ContextsWithConstraints.Reset();
		if (UseOrderedSubChunks() && (NumContextTask > 0))
		{
			// ordered sub-chunks: every assignment task must be done before its midphases are cut into sub-chunks
			UE::Tasks::Wait(BroadToNarrowTasks);
			ProduceCollisionsOrderedSubChunks(Dt, NumContextTask);
			return;
		}
		check(NumContextTask <= NumActiveBroadphaseContexts);
		// If bSingleWorkerPhysics is true NumActiveBroadphaseContexts should be equal to 1
		check(!bSingleWorkerPhysics || NumActiveBroadphaseContexts == 1);
		if (bSingleWorkerPhysics)
		{
			ProcessMidPhases(Dt, BroadphaseContexts[0]);
		}
		else
		{
			for (int32 ContextIndex = 0; ContextIndex < NumContextTask; ContextIndex++)
			{
				Private::FBroadPhaseContext& BroadphaseContext = BroadphaseContexts[ContextIndex];
				UE::Tasks::FTask ProcessMidPhaseTask = UE::Tasks::Launch(UE_SOURCE_LOCATION, [this, &BroadphaseContext, Dt, CVDContext]()
					{
						CVD_SCOPE_CONTEXT(CVDContext.Context);
						ProcessMidPhases(Dt, BroadphaseContext);
					}, BroadToNarrowTasks[ContextIndex], UE::Tasks::ETaskPriority::High);
				PendingTasks.Add(ProcessMidPhaseTask);
				ContextsWithConstraints.Add(ContextIndex);
			}
		}
	}

	

	// Redistribute the midphases among the contexts to even out the per-core work a bit
	void FSpatialAccelerationBroadPhase::RedistributeMidPhasesInContexts()
	{
		QUICK_SCOPE_CYCLE_COUNTER(STAT_Collisions_RedistributeMidPhases);

		if ((NumActiveBroadphaseContexts > 1) && CVars::bChaosMidPhaseRedistributionEnabled)
		{
			// We want this many midphases per worker
			const int32 NumMidPhasesPerContext = FMath::DivideAndRoundUp(NumMidPhases, NumActiveBroadphaseContexts);

			// Reserve array space
			for (int32 ContextIndex = 0; ContextIndex < NumActiveBroadphaseContexts; ++ContextIndex)
			{
				BroadphaseContexts[ContextIndex].MidPhases.Reserve(NumMidPhasesPerContext);
			}

			// Find the over-filled arrays and move elements to the under-filled arrays
			for (int32 SrcContextIndex = 0; SrcContextIndex < NumActiveBroadphaseContexts; ++SrcContextIndex)
			{
				TArray<FParticlePairMidPhase*>& SrcMidPhases = BroadphaseContexts[SrcContextIndex].MidPhases;
				int32 SrcNum = SrcMidPhases.Num();
				if (SrcNum > NumMidPhasesPerContext)
				{
					// SrcMidPhases is over-filled
					for (int32 DstContextIndex = 0; DstContextIndex < NumActiveBroadphaseContexts; ++DstContextIndex)
					{
						TArray<FParticlePairMidPhase*>& DstMidPhases = BroadphaseContexts[DstContextIndex].MidPhases;
						if ((DstContextIndex != SrcContextIndex) && (DstMidPhases.Num() < NumMidPhasesPerContext))
						{
							// DstMidPhases is under-filled, see how many elements we can move into it
							const int32 NumToMove = FMath::Min(SrcNum - NumMidPhasesPerContext, NumMidPhasesPerContext - DstMidPhases.Num());

							// Copy the elements from the end or Src to end of Dst (we will resize SrcMidPhases at the end)
							SrcNum -= NumToMove;
							DstMidPhases.Append(&SrcMidPhases[SrcNum], NumToMove);
							// ordered sub-chunks: move the sub-chunk estimates with their midphases
							TArray<int32>& SrcCosts = BroadphaseContexts[SrcContextIndex].MidPhaseCosts;
							TArray<int32>& DstCosts = BroadphaseContexts[DstContextIndex].MidPhaseCosts;
							if ((SrcCosts.Num() == SrcMidPhases.Num()) && (DstCosts.Num() + NumToMove == DstMidPhases.Num()))
							{
								DstCosts.Append(&SrcCosts[SrcNum], NumToMove);
							}

							if (SrcNum == NumMidPhasesPerContext)
							{
								break;
							}
						}
					}

					check(SrcNum == NumMidPhasesPerContext);
					if (BroadphaseContexts[SrcContextIndex].MidPhaseCosts.Num() == SrcMidPhases.Num())
					{
						BroadphaseContexts[SrcContextIndex].MidPhaseCosts.SetNum(SrcNum); // ordered sub-chunks
					}
					SrcMidPhases.SetNum(SrcNum);
				}
			}
		}
	}

	// Find or assign midphases to each of the overlapping particle pairs
	// @todo(chaos): optimize
	void FSpatialAccelerationBroadPhase::AssignMidPhases(Private::FBroadPhaseContext& BroadphaseContext)
	{
		SCOPE_CYCLE_COUNTER(STAT_Collisions_AssignMidPhases);

		Private::FCollisionContextAllocator* ContextAllocator = BroadphaseContext.CollisionContext.GetAllocator();

		BroadphaseContext.MidPhases.SetNum(BroadphaseContext.Overlaps.Num());

		int32 MidPhaseIndex = 0;
		for (int32 OverlapIndex = 0, OverlapEnd = BroadphaseContext.Overlaps.Num(); OverlapIndex < OverlapEnd; ++OverlapIndex)
		{
			Private::FBroadPhaseOverlap& Overlap = BroadphaseContext.Overlaps[OverlapIndex];

			// Check to see if the two particles are allowed to collide.
			// NOTE: this may also swap the order of the particles.
			Overlap.ApplyFilter(IgnoreCollisionManager, bNeedsResim);

			if (Overlap.bCollisionsEnabled)
			{
				if (CVars::ChaosOneWayInteractionPairCollisionMode == (int32)EOneWayInteractionPairCollisionMode::IgnoreCollision)
				{
					const bool bIsOneWay0 = FConstGenericParticleHandle(Overlap.Particles[0])->OneWayInteraction();
					const bool bIsOneWay1 = FConstGenericParticleHandle(Overlap.Particles[1])->OneWayInteraction();
					if (bIsOneWay0 && bIsOneWay1)
					{
						continue;
					}
				}

				// Get the midphase for this pair
				FParticlePairMidPhase* MidPhase = ContextAllocator->GetMidPhase(Overlap.Particles[0], Overlap.Particles[1], Overlap.Particles[Overlap.SearchParticleIndex], BroadphaseContext.CollisionContext);
				BroadphaseContext.MidPhases[MidPhaseIndex] = MidPhase;

				CVD_TRACE_MID_PHASE(MidPhase);

				++MidPhaseIndex;
			}
		}

		BroadphaseContext.MidPhases.SetNum(MidPhaseIndex);

		// midphase balance: set the expensive midphases aside for BalanceHeavyMidPhases, and total the rest's estimated cost.
		BroadphaseContext.HeavyMidPhases.Reset();
		BroadphaseContext.MidPhaseCost = 0;
		// ordered sub-chunks: the sub-chunk estimate of every midphase kept in MidPhases (same index)
		const bool bSubChunkCosts = UseOrderedSubChunks();
		BroadphaseContext.MidPhaseCosts.Reset();
		if (!bSingleWorkerPhysics && bMidPhaseBalanceThisStep)
		{
			if (bSubChunkCosts)
			{
				BroadphaseContext.MidPhaseCosts.SetNumUninitialized(MidPhaseIndex, EAllowShrinking::No);
			}
			int32 Write = 0;
			for (int32 Index = 0; Index < MidPhaseIndex; ++Index)
			{
				FParticlePairMidPhase* MidPhase = BroadphaseContext.MidPhases[Index];
				const int32 Cost = EstimateMidPhaseCost(MidPhase);
				if (Cost >= CVars::ChaosMidPhaseBalanceHeavyCost)
				{
					BroadphaseContext.HeavyMidPhases.Add(MidPhase);
				}
				else
				{
					if (bSubChunkCosts)
					{
						BroadphaseContext.MidPhaseCosts[Write] = EstimateSubChunkCost(MidPhase, Cost);
					}
					BroadphaseContext.MidPhases[Write++] = MidPhase;
					BroadphaseContext.MidPhaseCost += Cost;
				}
			}
			BroadphaseContext.MidPhases.SetNum(Write);
			if (bSubChunkCosts)
			{
				BroadphaseContext.MidPhaseCosts.SetNum(Write, EAllowShrinking::No);
			}
		}
		else if (bSubChunkCosts)
		{
			BroadphaseContext.MidPhaseCosts.SetNumUninitialized(MidPhaseIndex, EAllowShrinking::No);
			for (int32 Index = 0; Index < MidPhaseIndex; ++Index)
			{
				const FParticlePairMidPhase* MidPhase = BroadphaseContext.MidPhases[Index];
				BroadphaseContext.MidPhaseCosts[Index] = EstimateSubChunkCost(MidPhase, EstimateMidPhaseCost(MidPhase));
			}
		}
	}

	// midphase balance: deal the expensive midphases, longest first, to the context with the least estimated work. The order is
	// deterministic: heavies are collected in context order, sorted stably by cost, and ties go to the lowest context index.
	void FSpatialAccelerationBroadPhase::BalanceHeavyMidPhases(const int32 NumContexts)
	{
		QUICK_SCOPE_CYCLE_COUNTER(STAT_Collisions_BalanceHeavyMidPhases);

		struct FHeavy
		{
			FParticlePairMidPhase* MidPhase;
			int32 Cost;
		};
		TArray<FHeavy> Heavies;
		for (int32 ContextIndex = 0; ContextIndex < NumContexts; ++ContextIndex)
		{
			for (FParticlePairMidPhase* MidPhase : BroadphaseContexts[ContextIndex].HeavyMidPhases)
			{
				Heavies.Add({ MidPhase, EstimateMidPhaseCost(MidPhase) });
			}
			BroadphaseContexts[ContextIndex].HeavyMidPhases.Reset();
		}
		if (Heavies.Num() == 0)
		{
			return;
		}
		Algo::StableSort(Heavies, [](const FHeavy& L, const FHeavy& R) { return L.Cost > R.Cost; });
		for (const FHeavy& Heavy : Heavies)
		{
			int32 Best = 0;
			for (int32 ContextIndex = 1; ContextIndex < NumContexts; ++ContextIndex)
			{
				if (BroadphaseContexts[ContextIndex].MidPhaseCost < BroadphaseContexts[Best].MidPhaseCost)
				{
					Best = ContextIndex;
				}
			}
			BroadphaseContexts[Best].MidPhases.Add(Heavy.MidPhase);
			BroadphaseContexts[Best].MidPhaseCost += Heavy.Cost;
			// ordered sub-chunks: keep the sub-chunk estimates aligned with MidPhases
			if (UseOrderedSubChunks() && (BroadphaseContexts[Best].MidPhaseCosts.Num() + 1 == BroadphaseContexts[Best].MidPhases.Num()))
			{
				BroadphaseContexts[Best].MidPhaseCosts.Add(EstimateSubChunkCost(Heavy.MidPhase, Heavy.Cost));
			}
		}
	}

	// Process all the midphases: generate constraints and execute the narrowphase
	void FSpatialAccelerationBroadPhase::ProcessMidPhases(const FReal Dt, const Private::FBroadPhaseContext& BroadphaseContext)
	{
		SCOPE_CYCLE_COUNTER(STAT_Collisions_GenerateCollisions);

		// Prefetch initial set of MidPhases
		const int32 PrefetchLookahead = 4;
		const int32 NumContextMidPhases = BroadphaseContext.MidPhases.Num();
		for (int32 Index = 0; Index < NumContextMidPhases && Index < PrefetchLookahead; Index++)
		{
			BroadphaseContext.MidPhases[Index]->CachePrefetch();
		}

		// slow collision task census (diagnostic): per-midphase cycles for the census of a slow task
		const FRealSingle CensusMs = CVars::ChaosMidPhaseCensusMs;
		TOptional<FMemMark> CensusMark;
		TArray<uint64, TMemStackAllocator<>> CensusCycles;
		uint64 CensusStart = 0;
		if ((CensusMs > FRealSingle(0)) && (NumContextMidPhases > 0))
		{
			CensusMark.Emplace(FMemStack::Get());
			CensusCycles.SetNumZeroed(NumContextMidPhases);
			CensusStart = FPlatformTime::Cycles64();
		}

		for (int32 Index = 0; Index < NumContextMidPhases; Index++)
		{
			// Prefetch next MidPhase
			if (Index + PrefetchLookahead < NumContextMidPhases)
			{
				BroadphaseContext.MidPhases[Index + PrefetchLookahead]->CachePrefetch();
			}

			FParticlePairMidPhase* MidPhase = BroadphaseContext.MidPhases[Index];
			const FGeometryParticleHandle* Particle0 = MidPhase->GetParticle0();
			const FGeometryParticleHandle* Particle1 = MidPhase->GetParticle1();
			if ((Particle0 != nullptr) && (Particle1 != nullptr))
			{
				const uint64 CensusMidPhaseStart = CensusCycles.IsEmpty() ? 0 : FPlatformTime::Cycles64();

				// Run MidPhase + NarrowPhase
				MidPhase->GenerateCollisions(BroadphaseContext.CollisionContext.GetSettings().BoundsExpansion, Dt, BroadphaseContext.CollisionContext);

				if (!CensusCycles.IsEmpty())
				{
					CensusCycles[Index] = FPlatformTime::Cycles64() - CensusMidPhaseStart;
				}
			}

			CVD_TRACE_MID_PHASE(MidPhase);
		}

		if (!CensusCycles.IsEmpty())
		{
			const double TaskMs = FPlatformTime::ToMilliseconds64(FPlatformTime::Cycles64() - CensusStart);
			if (TaskMs >= double(CensusMs))
			{
				Private::LogMidPhaseCensus(MakeArrayView(BroadphaseContext.MidPhases), MakeArrayView(CensusCycles), TaskMs);
			}
		}

		PHYSICS_CSV_CUSTOM_EXPENSIVE(PhysicsCounters, NumFromBroadphase, NumPotentials, ECsvCustomStatOp::Accumulate);
	}

	// ordered sub-chunks: the loop of ProcessMidPhases over a range of one context's midphases, run with the given collision context
	// (the settings are the same object for every context; its allocator receives the new constraints). Same calls in the same order.
	void FSpatialAccelerationBroadPhase::ProcessMidPhaseRange(const FReal Dt, const FCollisionContext& CollisionContext, const TArrayView<FParticlePairMidPhase* const> RangeMidPhases)
	{
		SCOPE_CYCLE_COUNTER(STAT_Collisions_GenerateCollisions);

		const int32 PrefetchLookahead = 4;
		const int32 NumRangeMidPhases = RangeMidPhases.Num();
		for (int32 Index = 0; Index < NumRangeMidPhases && Index < PrefetchLookahead; Index++)
		{
			RangeMidPhases[Index]->CachePrefetch();
		}

		// slow collision task census (diagnostic): the census of a slow sub-chunk
		const FRealSingle CensusMs = CVars::ChaosMidPhaseCensusMs;
		TOptional<FMemMark> CensusMark;
		TArray<uint64, TMemStackAllocator<>> CensusCycles;
		uint64 CensusStart = 0;
		if ((CensusMs > FRealSingle(0)) && (NumRangeMidPhases > 0))
		{
			CensusMark.Emplace(FMemStack::Get());
			CensusCycles.SetNumZeroed(NumRangeMidPhases);
			CensusStart = FPlatformTime::Cycles64();
		}

		for (int32 Index = 0; Index < NumRangeMidPhases; Index++)
		{
			if (Index + PrefetchLookahead < NumRangeMidPhases)
			{
				RangeMidPhases[Index + PrefetchLookahead]->CachePrefetch();
			}

			FParticlePairMidPhase* MidPhase = RangeMidPhases[Index];
			const FGeometryParticleHandle* Particle0 = MidPhase->GetParticle0();
			const FGeometryParticleHandle* Particle1 = MidPhase->GetParticle1();
			if ((Particle0 != nullptr) && (Particle1 != nullptr))
			{
				const uint64 CensusMidPhaseStart = CensusCycles.IsEmpty() ? 0 : FPlatformTime::Cycles64();

				MidPhase->GenerateCollisions(CollisionContext.GetSettings().BoundsExpansion, Dt, CollisionContext);

				if (!CensusCycles.IsEmpty())
				{
					CensusCycles[Index] = FPlatformTime::Cycles64() - CensusMidPhaseStart;
				}
			}

			CVD_TRACE_MID_PHASE(MidPhase);
		}

		if (!CensusCycles.IsEmpty())
		{
			const double TaskMs = FPlatformTime::ToMilliseconds64(FPlatformTime::Cycles64() - CensusStart);
			if (TaskMs >= double(CensusMs))
			{
				Private::LogMidPhaseCensus(RangeMidPhases, MakeArrayView(CensusCycles), TaskMs);
			}
		}
	}

	// ordered sub-chunks: claim sub-chunks until none is left. Slot is the index of the collision context whose allocator this
	// participant uses (one participant per slot, so no allocator is used by two threads at once).
	void FSpatialAccelerationBroadPhase::RunOrderedSubChunks(const FReal Dt, const int32 Slot)
	{
		const FCollisionContext& SlotContext = BroadphaseContexts[Slot].CollisionContext;
		const TArray<FPBDCollisionConstraint*>& SlotList = SlotContext.GetAllocator()->NewActiveConstraints;
		const int32 NumSubChunks = SubChunks.Num();
		while (true)
		{
			const int32 Claim = SubChunkNext.fetch_add(1, std::memory_order_relaxed);
			if (Claim >= NumSubChunks)
			{
				break;
			}
			FOrderedSubChunk& SubChunk = SubChunks[SubChunkOrder[Claim]];
			SubChunk.Slot = Slot;
			SubChunk.OutBegin = SlotList.Num();
			const TArray<FParticlePairMidPhase*>& ContextMidPhases = BroadphaseContexts[SubChunk.Context].MidPhases;
			ProcessMidPhaseRange(Dt, SlotContext, TArrayView<FParticlePairMidPhase* const>(ContextMidPhases.GetData() + SubChunk.Begin, SubChunk.End - SubChunk.Begin));
			SubChunk.OutEnd = SlotList.Num();
		}
	}

	void FSpatialAccelerationBroadPhase::ProduceCollisionsOrderedSubChunks(const FReal Dt, const int32 NumContexts)
	{
		QUICK_SCOPE_CYCLE_COUNTER(STAT_Collisions_OrderedSubChunks);

		FChaosVDContextWrapper CVDContext;
		CVD_GET_WRAPPED_CURRENT_CONTEXT(CVDContext);

		// Participants: the calling thread and the helpers, one collision context (allocator) each
		const int32 NumWorkers = FMath::Max(0, FTaskGraphInterface::Get().GetNumWorkerThreads());
		const int32 RequestedHelpers = (CVars::ChaosOrderedSubChunksHelpers > 0) ? CVars::ChaosOrderedSubChunksHelpers : NumWorkers;
		const int32 MaxParticipants = FMath::Max(1, FMath::Min(1 + RequestedHelpers, NumActiveBroadphaseContexts));

		// 1. Cut each context's midphases into runs by estimated cost (a midphase at or above the cut cost is a run of its own)
		int64 TotalCost = 0;
		for (int32 ContextIndex = 0; ContextIndex < NumContexts; ++ContextIndex)
		{
			const Private::FBroadPhaseContext& Context = BroadphaseContexts[ContextIndex];
			if (Context.MidPhaseCosts.Num() == Context.MidPhases.Num())
			{
				for (const int32 Cost : Context.MidPhaseCosts)
				{
					TotalCost += Cost;
				}
			}
			else
			{
				TotalCost += Context.MidPhases.Num(); // estimates missing (the switch changed during the step): one per midphase
			}
		}
		const int64 CutCost = FMath::Max<int64>(1, TotalCost / FMath::Max<int64>(1, int64(MaxParticipants) * FMath::Max(1, CVars::ChaosOrderedSubChunksPerThread)));
		SubChunks.Reset();
		for (int32 ContextIndex = 0; ContextIndex < NumContexts; ++ContextIndex)
		{
			const Private::FBroadPhaseContext& Context = BroadphaseContexts[ContextIndex];
			const int32 Num = Context.MidPhases.Num();
			const bool bHasCosts = (Context.MidPhaseCosts.Num() == Num);
			int32 Begin = 0;
			int64 Acc = 0;
			for (int32 Index = 0; Index < Num; ++Index)
			{
				const int32 Cost = bHasCosts ? Context.MidPhaseCosts[Index] : 1;
				if ((Index > Begin) && (Acc + Cost > CutCost))
				{
					SubChunks.Add({ ContextIndex, Begin, Index, int32(FMath::Min<int64>(Acc, MAX_int32)), INDEX_NONE, 0, 0 });
					Begin = Index;
					Acc = 0;
				}
				Acc += Cost;
			}
			if (Num > Begin)
			{
				SubChunks.Add({ ContextIndex, Begin, Num, int32(FMath::Min<int64>(Acc, MAX_int32)), INDEX_NONE, 0, 0 });
			}
		}
		const int32 NumSubChunks = SubChunks.Num();

		// 2. Claim order: the costliest first (ties by position). Execution order only: the results are placed by position.
		SubChunkOrder.SetNumUninitialized(NumSubChunks, EAllowShrinking::No);
		for (int32 Index = 0; Index < NumSubChunks; ++Index)
		{
			SubChunkOrder[Index] = Index;
		}
		Algo::StableSort(SubChunkOrder, [this](const int32 L, const int32 R) { return SubChunks[L].Cost > SubChunks[R].Cost; });

		// 3. Each context's list as it was before the narrow phase moves aside (it is empty in practice); the slots record where they start
		SubChunkContextLists.SetNum(FMath::Max(SubChunkContextLists.Num(), NumContexts));
		for (int32 ContextIndex = 0; ContextIndex < NumContexts; ++ContextIndex)
		{
			SubChunkContextLists[ContextIndex].Reset();
			Swap(SubChunkContextLists[ContextIndex], BroadphaseContexts[ContextIndex].CollisionContext.Allocator->NewActiveConstraints);
		}
		const int32 NumParticipants = FMath::Max(1, FMath::Min(MaxParticipants, NumSubChunks));
		SubChunkSlotBase.SetNumUninitialized(NumParticipants, EAllowShrinking::No);
		for (int32 Slot = 0; Slot < NumParticipants; ++Slot)
		{
			SubChunkSlotBase[Slot] = BroadphaseContexts[Slot].CollisionContext.Allocator->NewActiveConstraints.Num();
		}

		// 4. Run: helpers on slots 1.., the calling thread on slot 0
		SubChunkNext.store(0, std::memory_order_relaxed);
		SubChunkHelperTasks.Reset();
		for (int32 Slot = 1; Slot < NumParticipants; ++Slot)
		{
			SubChunkHelperTasks.Add(UE::Tasks::Launch(UE_SOURCE_LOCATION, [this, Dt, Slot, CVDContext]()
				{
					CVD_SCOPE_CONTEXT(CVDContext.Context);
					RunOrderedSubChunks(Dt, Slot);
				}, UE::Tasks::ETaskPriority::High));
		}
		RunOrderedSubChunks(Dt, 0);
		UE::Tasks::Wait(SubChunkHelperTasks);
		SubChunkHelperTasks.Reset();

		// 5. Append each sub-chunk's constraints to its context in sub-chunk order (context by context, midphase order within each),
		// then give the slots their lists back as they were and the contexts their merged lists
		for (const FOrderedSubChunk& SubChunk : SubChunks)
		{
			const int32 Count = SubChunk.OutEnd - SubChunk.OutBegin;
			if (Count > 0)
			{
				const TArray<FPBDCollisionConstraint*>& SlotList = BroadphaseContexts[SubChunk.Slot].CollisionContext.Allocator->NewActiveConstraints;
				SubChunkContextLists[SubChunk.Context].Append(SlotList.GetData() + SubChunk.OutBegin, Count);
			}
		}
		for (int32 Slot = 0; Slot < NumParticipants; ++Slot)
		{
			BroadphaseContexts[Slot].CollisionContext.Allocator->NewActiveConstraints.SetNum(SubChunkSlotBase[Slot], EAllowShrinking::No);
		}
		for (int32 ContextIndex = 0; ContextIndex < NumContexts; ++ContextIndex)
		{
			Swap(SubChunkContextLists[ContextIndex], BroadphaseContexts[ContextIndex].CollisionContext.Allocator->NewActiveConstraints);
		}

		// 6. The gather sees the contexts in index order, as after the per-context tasks (their work is done: empty task handles)
		PendingTasks.SetNum(NumContexts);
		for (int32 ContextIndex = 0; ContextIndex < NumContexts; ++ContextIndex)
		{
			PendingTasks[ContextIndex] = UE::Tasks::FTask();
			ContextsWithConstraints.Add(ContextIndex);
		}

		PHYSICS_CSV_CUSTOM_EXPENSIVE(PhysicsCounters, NumFromBroadphase, NumPotentials, ECsvCustomStatOp::Accumulate);
	}

	void FSpatialAccelerationBroadPhase::CheckOverlapResults()
	{
#if CHAOS_CHECK_BROADPHASE
		// Make sure that no particle pair is in the overlap lists twice which will cause a race condition
		// in the narrow phase as multiple threads will attempt to build the same constraint(s) leading to
		// buffer overruns and who knows what other craziness.
		TSet<uint64> ParticlePairKeys;
		for (int32 ContextIndex = 0; ContextIndex < NumActiveBroadphaseContexts; ++ContextIndex)
		{
			for (const Private::FBroadPhaseOverlap& Overlap : BroadphaseContexts[ContextIndex].Overlaps)
			{
				if (Overlap.bCollisionsEnabled)
				{
					const Private::FCollisionParticlePairKey PairKey = Private::FCollisionParticlePairKey(Overlap.Particles[0], Overlap.Particles[1]);
					const bool bIsInSet = ParticlePairKeys.Contains(PairKey.GetKey());
					if (ensure(!bIsInSet))
					{
						ParticlePairKeys.Add(PairKey.GetKey());
					}
					else
					{
						// Last time this happened it was because a particle was in multiple views that should be mutually exclusive
						UE_LOGF(LogChaos, Fatal, "Broadphase overlaps generated the same particle pair twice");
					}
				}
			}
		}
#endif
	}
}