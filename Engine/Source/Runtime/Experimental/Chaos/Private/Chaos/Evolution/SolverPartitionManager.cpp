// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#include "Chaos/Evolution/SolverPartitionManager.h"
#include "Chaos/Evolution/SolverConstraintContainer.h"
#include "Chaos/ConstraintHandle.h"
#include "Chaos/ParticleHandle.h"

#include "GenericPlatform/GenericPlatformMath.h"
#include "Algo/Sort.h"
#include "Chaos/Framework/Parallel.h"
#include "ChaosLog.h"
#include "ProfilingDebugging/CpuProfilerTrace.h"
#include <atomic>

namespace Chaos
{
	namespace CVars
	{
		int32 Chaos_SolverPartitionManager_Partitioning = 0;
		FAutoConsoleVariableRef CVarChaosSolverPartitionManagerPartitioning(TEXT("p.Chaos.Solver.PartitionManager.Partitioning"), Chaos_SolverPartitionManager_Partitioning, TEXT("Create partitions for the constraint solver, 0: off, 1: greedy graph coloring, 2: spatial regions (p.Chaos.Solver.PartitionManager.Regions; a different but deterministic solve order, so results differ from the serial solve: validate your scenes)."));

		int32 Chaos_SolverPartitionManager_ParallelSolve = -1;
		FAutoConsoleVariableRef CVarChaosSolverPartitionManagerParallelMode(TEXT("p.Chaos.Solver.PartitionManager.ParallelSolve"), Chaos_SolverPartitionManager_ParallelSolve, TEXT("Execute the constraint solver in parallel, -1: default (i.e. off without partitioning, on with partitioning), 0: off, 1: on (task-graph parallel)."), ECVF_Cheat);

		int32 Chaos_SolverPartitionManager_MinBatchSize = 200;
		FAutoConsoleVariableRef CVarChaosSolverPartitionManagerBatchSize(TEXT("p.Chaos.Solver.PartitionManager.MinBatchSize"), Chaos_SolverPartitionManager_MinBatchSize, TEXT("Minimum number of constraints or bodies per solver batch."));

		int32 Chaos_SolverPartitionManager_MinConstraintsForColoring = 1000;
		FAutoConsoleVariableRef CVarChaosSolverPartitionManagerMinConstraintsForColoring(TEXT("p.Chaos.Solver.PartitionManager.MinConstraintsForColoring"), Chaos_SolverPartitionManager_MinConstraintsForColoring, TEXT("Minimum number of constraints per constraint type needed to activate coloring."));

		// spatial region partitioning: Partitioning 2 = spatial regions (FSpatialRegionPartitioning).
		int32 Chaos_SolverPartitionManager_Regions = 6;
		FAutoConsoleVariableRef CVarChaosSolverPartitionManagerRegions(TEXT("p.Chaos.Solver.PartitionManager.Regions"), Chaos_SolverPartitionManager_Regions,
			TEXT("The number of slab regions of p.Chaos.Solver.PartitionManager.Partitioning 2 (2..16; the solve order, so the trajectory, depends on it)."));

		int32 Chaos_SolverPartitionManager_RegionsMinConstraints = 512;
		FAutoConsoleVariableRef CVarChaosSolverPartitionManagerRegionsMinConstraints(TEXT("p.Chaos.Solver.PartitionManager.RegionsMinConstraints"), Chaos_SolverPartitionManager_RegionsMinConstraints,
			TEXT("A container with fewer constraints is not partitioned (the 5.8.3 serial solve)."));

		// The fused-wave solve of a group that solves in parallel.
		int32 Chaos_SolverPartitionManager_FusedWaves = 0;
		FAutoConsoleVariableRef CVarChaosSolverPartitionManagerFusedWaves(TEXT("p.Chaos.Solver.PartitionManager.FusedWaves"), Chaos_SolverPartitionManager_FusedWaves,
			TEXT("1 = a group that solves in parallel runs its solve waves synchronously with helper tasks that claim units and spin between waves (the same ranges in the same order: exact); 0 = one task per unit chained by prerequisites (default). Trades worker threads that spin between waves (and are not free for other tasks meanwhile) for less dispatch latency per wave."));

		int32 Chaos_SolverPartitionManager_FusedWaveHelpers = 0;
		FAutoConsoleVariableRef CVarChaosSolverPartitionManagerFusedWaveHelpers(TEXT("p.Chaos.Solver.PartitionManager.FusedWaveHelpers"), Chaos_SolverPartitionManager_FusedWaveHelpers,
			TEXT("Helper tasks beside the calling thread (0 = the largest wave's units minus one, at most the workers minus one)."));

		int32 Chaos_SolverPartitionManager_FusedWaveSpinYields = 4096;
		FAutoConsoleVariableRef CVarChaosSolverPartitionManagerFusedWaveSpinYields(TEXT("p.Chaos.Solver.PartitionManager.FusedWaveSpinYields"), Chaos_SolverPartitionManager_FusedWaveSpinYields,
			TEXT("A waiting participant spins this many times (a pause) before it yields its time slice between checks."));

		int32 Chaos_SolverPartitionManager_RegionsLog = 0;
		FAutoConsoleVariableRef CVarChaosSolverPartitionManagerRegionsLog(TEXT("p.Chaos.Solver.PartitionManager.RegionsLog"), Chaos_SolverPartitionManager_RegionsLog,
			TEXT("Diagnostic: log every Nth partitioned container (constraints, bodies, per-region and boundary counts); 0 = off."));

		extern int32 ChaosSolverParallelPrepare;    // parallel prepare, defined in PBDCollisionContainerSolver.cpp
		extern int32 ChaosSolverParallelPrepareMin; // parallel prepare
	}

	namespace Private
	{
		FSolverPartitionManager::FSolverPartitionManager(Chaos::FConstraintContainerSolver& ContainerIn, FPasskey Passkey)
			: Container(ContainerIn)
		{
		}

		FSolverPartitionManager::~FSolverPartitionManager()
		{
		}

		const TArray<TArray<int32>>& FSolverPartitionManager::GetConstraintsBatchIndices() const
		{
			return ConstraintsBatchIndices;
		}

		int32 FGreedyConstraintColoring::PreparePartitions()
		{
			Reset();
			ColorConstraints();
			AssignParallelBatchIndices();
			return ColorStartIndices.Num();
		}

		FGreedyConstraintColoring::FGreedyConstraintColoring(Chaos::FConstraintContainerSolver& ContainerIn, FPasskey Passkey)
			: FSolverPartitionManager(ContainerIn, Passkey)
		{
		}

		void FGreedyConstraintColoring::ColorConstraints()
		{
			const int32 NumConstraints = Container.GetNumConstraints();
			const bool bIsPartitioningSupported = Container.SupportsPartitioning();

			// Do not color if partitioning not supported for this container type or if there are too few constraints in the container.
			if (!bIsPartitioningSupported || NumConstraints < CVars::Chaos_SolverPartitionManager_MinConstraintsForColoring)
			{
				return;
			}

			QUICK_SCOPE_CYCLE_COUNTER(STAT_GreedyConstraintColoring_ColorConstraints);

			// Collects all particles constrained to the constraints in the container
			// 2 particles per constraints if implemented for this container type
			{
				QUICK_SCOPE_CYCLE_COUNTER(STAT_GreedyConstraintColoring_GetParticlesFromConstraintContainer);

				Container.GetAllConstrainedParticles(ConstrainedParticles);
				check(ConstrainedParticles.Num() % 2 == 0);
			}

			// Dereference each particle once, store ParticleIdx directly.
			// Particle->ParticleIdx is SOA-local (not globally unique across SOAs), so particles from different SOAs can alias. 
			// Coloring is never incorrect but can lead to less parallelism if particles from different SOAs with the same ParticleIdx are connect by a constraint.
			{
				QUICK_SCOPE_CYCLE_COUNTER(STAT_GreedyConstraintColoring_GetBodyIndices);

				BodyIndices.Reserve(ConstrainedParticles.Num());
				int32 MaxDynamicParticleIdx = INDEX_NONE;
				for (const FGeometryParticleHandle* Particle : ConstrainedParticles)
				{
					if (Particle)
					{
						const FPBDRigidParticleHandle* Rigid = Particle->CastToRigidParticle();
						// Only dynamic, non-sleeping particles will be updated by a constraint and need to considered for coloring.
						if (Rigid && Rigid->IsDynamic() && !Rigid->IsSleeping())
						{
							const int32 SOAIdx = Particle->ParticleIdx;
							MaxDynamicParticleIdx = FMath::Max(MaxDynamicParticleIdx, SOAIdx);
							BodyIndices.Add(SOAIdx);
							continue;
						}
					}
					BodyIndices.Add(INDEX_NONE);
				}
				check(BodyIndices.Num() % 2 == 0);

				BodyColors.SetNumUninitialized(MaxDynamicParticleIdx + 1);
				FMemory::Memzero(BodyColors.GetData(), sizeof(uint64) * BodyColors.Num());
			}

			// Determine color for each constraint by looking for the smallest available color indices not carried by the connected bodies.
			{
				QUICK_SCOPE_CYCLE_COUNTER(STAT_GreedyConstraintColoring_DetermineColor);

				ConstraintColorIndices.Reserve(NumConstraints);
				CountColors.Reserve(MaxColors + 1);

				for (int32 SlotIdx = 0; SlotIdx < BodyIndices.Num(); SlotIdx += 2)
				{
					const int32 BodyIdx0 = BodyIndices[SlotIdx];
					const int32 BodyIdx1 = BodyIndices[SlotIdx + 1];

					// BodyIdx == INDEX_NONE means the body is not-dynamic or sleeping.
					// It will not be updated by the constraint and does not need to be colored.
					uint64* BodyColors0 = (BodyIdx0 > INDEX_NONE) ? &BodyColors[BodyIdx0] : nullptr;
					uint64* BodyColors1 = (BodyIdx1 > INDEX_NONE) ? &BodyColors[BodyIdx1] : nullptr;

					// Greedy coloring: combine both particles' used-color bit masks and find the lowest free bit.
					// 4-bit example: 
					//  - Body0 already connected to constraint of color 2 => 0100
					//  - Body1 already connected to constraints of color 0 and 3 => 1001
					//  - Combined UsedColorsMask => 0100 | 1001 => 1101
					//  - Combined FreeColorsMask => ~1101       => 0010
					//  - CountTrailingZeros returns 1 => color 1 is still available for both bodies
					const uint64 UsedColorsMask = (BodyColors0 ? *BodyColors0 : 0) | (BodyColors1 ? *BodyColors1 : 0);
					const uint64 FreeColorsMask = ~UsedColorsMask;

					// If >MaxColors constraints share this particle, we have run out of space in the bitmask.
					// UsedColorsMask == 0xFFFFFFFFFFFFFFFF and FreeColorsMask == 0x0000000000000000.
					// The constraint will be added to MaxColors (now 64) which will be processed in series by the solver.
					const int32 ColorIndex = FreeColorsMask != 0 ? (int32)FPlatformMath::CountTrailingZeros64(FreeColorsMask) : MaxColors;

					// Add color index to a contiguous TArray.
					ConstraintColorIndices.Add(ColorIndex);

					// Mark the chosen color as taken for both connected bodies.
					if (ColorIndex < MaxColors)
					{
						// Set the i-th right-most bit to 1 for ColorIndex = i.
						const uint64 ColorBit = uint64(1) << ColorIndex;
						if (BodyColors0)
						{
							*BodyColors0 |= ColorBit;
						}
						if (BodyColors1)
						{
							*BodyColors1 |= ColorBit;
						}
					}

					// Keep track of the highest color index and how often every color appears.
					if (ColorIndex >= CountColors.Num())
					{
						// Add a counter for a new color
						CountColors.Add(1);
					}
					else
					{
						// Count up for an existing color
						++CountColors[ColorIndex];
					}
				}
			}

			// Find the start index of each color in the array of sorted constraints.
			const int32 NumColors = CountColors.Num();
			ColorStartIndices.SetNumUninitialized(NumColors);
			if (NumColors > 0)
			{
				QUICK_SCOPE_CYCLE_COUNTER(STAT_GreedyConstraintColoring_DetermineStartIndices);

				int32 ColorStartIndex = 0;
				ColorStartIndices[0] = ColorStartIndex;
				for (int32 ColorIndex = 1; ColorIndex < ColorStartIndices.Num(); ++ColorIndex)
				{
					ColorStartIndex += CountColors[ColorIndex - 1];
					ColorStartIndices[ColorIndex] = ColorStartIndex;
				}
			}

			// Sort the constraints according to their colors indices while maintaining relative order.
			{
				QUICK_SCOPE_CYCLE_COUNTER(STAT_GreedyConstraintColoring_SortConstraints);
				check(!ConstraintColorIndices.IsEmpty());
				check(!ColorStartIndices.IsEmpty());
				if (!Container.SortConstraintsByPartitionIndex(ConstraintColorIndices, ColorStartIndices))
				{
					// If the sort function is not implemented for this container type, do not parallelize and flush out ColorStartIndices.
					ColorStartIndices.Reset();
				}
			}
		}

		void FGreedyConstraintColoring::AssignParallelBatchIndices()
		{
			if (!ColorStartIndices.IsEmpty())
			{
				QUICK_SCOPE_CYCLE_COUNTER(STAT_GreedyConstraintColoring_AssignParallelBatchIndices);

				ConstraintsBatchIndices.SetNum(ColorStartIndices.Num());

				const int32 NumConstraints = Container.GetNumConstraints();
				const int32 MinConstraintsPerTask = CVars::Chaos_SolverPartitionManager_MinBatchSize;
				const int32 NumWorkerThreads = (FApp::ShouldUseThreadingForPerformance() && !bSingleWorkerPhysics) ? FMath::Min(FTaskGraphInterface::Get().GetNumWorkerThreads(), Chaos::MaxNumWorkers) : 1;

				for (int32 SerialIndex = 0; SerialIndex < ColorStartIndices.Num(); ++SerialIndex)
				{
					check(NumConstraints >= SerialIndex);
					if (SerialIndex >= MaxColors)
					{
						// Make sure this the max SerialIndex if we exceed MaxColors.
						check(SerialIndex == ColorStartIndices.Num() - 1);
						ConstraintsBatchIndices[SerialIndex].Reset(1);
						ConstraintsBatchIndices[SerialIndex].Add(ColorStartIndices[SerialIndex]);
						return;
					}

					const int32 SerialStartIndex = ColorStartIndices[SerialIndex];
					const int32 SerialEndIndex = SerialIndex < (ColorStartIndices.Num() - 1) ? (ColorStartIndices[SerialIndex + 1]) : (NumConstraints);
					const int32 NumConstraintsPerParallelBatch = SerialEndIndex - SerialStartIndex;
					const int32 ConstraintsByTask = FMath::Max(FMath::DivideAndRoundUp(NumConstraintsPerParallelBatch, NumWorkerThreads), MinConstraintsPerTask);
					const int32 NumConstraintBatches = FMath::Max(FMath::DivideAndRoundUp(NumConstraintsPerParallelBatch, ConstraintsByTask), 1);

					ConstraintsBatchIndices[SerialIndex].Reset(NumConstraintBatches);

					for (int32 ParallelIndex = 0; ParallelIndex < NumConstraintBatches; ++ParallelIndex)
					{
						const int32 BatchStartIndex = SerialStartIndex + ParallelIndex * ConstraintsByTask;
						check(NumConstraints >= BatchStartIndex);

						// Assign start indices of all parallel batches of this serial batch
						ConstraintsBatchIndices[SerialIndex].Add(BatchStartIndex);
					}
				}
			}
		}

		FSpatialRegionPartitioning::FSpatialRegionPartitioning(Chaos::FConstraintContainerSolver& ContainerIn, FPasskey Passkey)
			: FSolverPartitionManager(ContainerIn, Passkey)
		{
		}

		// parallel prepare (p.Chaos.Solver.ParallelPrepare): BodyOrder sorted by (BodyKey, BodyUniqueIdx), the comparison of
		// PreparePartitions' Before. The UniqueIdx are distinct, so without NaN keys that comparison is a strict total order and has
		// exactly one sorted arrangement: sorting runs in parallel and merging them gives the order Algo::Sort gives. A NaN key (no
		// such order) or a small body count returns false, and the caller sorts serially as before.
		bool FSpatialRegionPartitioning::SortBodiesParallel(const int32 NumBodies)
		{
			if ((CVars::ChaosSolverParallelPrepare <= 0) || (NumBodies < FMath::Max(2, CVars::ChaosSolverParallelPrepareMin / 2)))
			{
				return false;
			}
			TRACE_CPUPROFILER_EVENT_SCOPE(Chaos_Regions_SortBodiesParallel);
			BodySortItems.SetNumUninitialized(NumBodies, EAllowShrinking::No);
			for (int32 Body = 0; Body < NumBodies; ++Body)
			{
				const FReal Key = BodyKey[Body];
				if (FMath::IsNaN(Key))
				{
					return false;
				}
				BodySortItems[Body] = { Key, BodyUniqueIdx[Body], Body };
			}
			auto Less = [](const FBodySortItem& A, const FBodySortItem& B)
			{
				return (A.Key < B.Key) || ((A.Key == B.Key) && (A.UniqueIdx < B.UniqueIdx));
			};

			constexpr int32 MaxRuns = 8;
			const int32 NumWorkers = FMath::Max(1, FTaskGraphInterface::Get().GetNumWorkerThreads());
			const int32 NumRuns = FMath::Clamp(FMath::Min(NumWorkers, NumBodies / 256), 1, MaxRuns);
			const int32 RunSize = FMath::DivideAndRoundUp(NumBodies, NumRuns);
			PhysicsParallelFor(NumRuns, [this, NumBodies, RunSize, &Less](const int32 Run)
			{
				const int32 Begin = Run * RunSize;
				const int32 End = FMath::Min(NumBodies, Begin + RunSize);
				if (End > Begin)
				{
					Algo::Sort(TArrayView<FBodySortItem>(BodySortItems.GetData() + Begin, End - Begin), Less);
				}
			}, NumRuns == 1);

			int32 Heads[MaxRuns];
			int32 Ends[MaxRuns];
			for (int32 Run = 0; Run < NumRuns; ++Run)
			{
				Heads[Run] = FMath::Min(NumBodies, Run * RunSize);
				Ends[Run] = FMath::Min(NumBodies, (Run + 1) * RunSize);
			}
			for (int32 Out = 0; Out < NumBodies; ++Out)
			{
				int32 Best = INDEX_NONE;
				for (int32 Run = 0; Run < NumRuns; ++Run)
				{
					if ((Heads[Run] < Ends[Run]) && ((Best == INDEX_NONE) || Less(BodySortItems[Heads[Run]], BodySortItems[Heads[Best]])))
					{
						Best = Run;
					}
				}
				check(Best != INDEX_NONE);
				BodyOrder[Out] = BodySortItems[Heads[Best]++].Body;
			}
			return true;
		}

		void FSpatialRegionPartitioning::Reset()
		{
			ConstrainedParticles.Reset();
			SlotBody.Reset();
			SlotUniqueIdx.Reset();
			SlotX.Reset();
			BodyUniqueIdx.Reset();
			BodyKey.Reset();
			BodyPos.Reset();
			BodyWeight.Reset();
			BodyRegion.Reset();
			BodyOrder.Reset();
			PartitionIndices.Reset();
			PrefixSum.Reset();
			Counts.Reset();
			ConstraintsBatchIndices.Reset();
		}

		int32 FSpatialRegionPartitioning::PreparePartitions()
		{
			Reset();
			const int32 NumConstraints = Container.GetNumConstraints();
			const int32 K = FMath::Clamp(CVars::Chaos_SolverPartitionManager_Regions, 1, 16);
			if (!Container.SupportsPartitioning() || (K < 2) || (NumConstraints < FMath::Max(2, CVars::Chaos_SolverPartitionManager_RegionsMinConstraints)))
			{
				return 0;
			}
			QUICK_SCOPE_CYCLE_COUNTER(STAT_SpatialRegionPartitioning_PreparePartitions);

			// 1. The awake dynamic bodies in first-appearance order (a direct table by UniqueIdx), and their positions
			Container.GetAllConstrainedParticles(ConstrainedParticles);
			check(ConstrainedParticles.Num() == 2 * NumConstraints);
			SlotBody.SetNumUninitialized(2 * NumConstraints);
			SlotUniqueIdx.SetNumUninitialized(2 * NumConstraints);
			SlotX.SetNumUninitialized(2 * NumConstraints);
			{
				// parallel particle reads: the particle reads in parallel chunks, each slot into its own entries
				constexpr int32 ReadChunk = 512;
				const int32 NumSlots = 2 * NumConstraints;
				PhysicsParallelFor(FMath::DivideAndRoundUp(NumSlots, ReadChunk), [this, NumSlots](const int32 Chunk)
				{
					const int32 End = FMath::Min(NumSlots, (Chunk + 1) * ReadChunk);
					for (int32 Slot = Chunk * ReadChunk; Slot < End; ++Slot)
					{
						const FGeometryParticleHandle* Particle = ConstrainedParticles[Slot];
						const FPBDRigidParticleHandle* Rigid = (Particle != nullptr) ? Particle->CastToRigidParticle() : nullptr;
						const int32 UniqueIdx = (Particle != nullptr) ? Particle->UniqueIdx().Idx : INDEX_NONE;
						const bool bAwakeDynamic = (Rigid != nullptr) && Rigid->IsDynamic() && !Rigid->IsSleeping() && (UniqueIdx >= 0);
						SlotUniqueIdx[Slot] = bAwakeDynamic ? UniqueIdx : INDEX_NONE;
						if (bAwakeDynamic)
						{
							SlotX[Slot] = Particle->GetX();
						}
					}
				});
			}
			FVec3 Min(TNumericLimits<FReal>::Max());
			FVec3 Max(TNumericLimits<FReal>::Lowest());
			for (int32 Slot = 0; Slot < 2 * NumConstraints; ++Slot)
			{
				const int32 UniqueIdx = SlotUniqueIdx[Slot];
				if (UniqueIdx == INDEX_NONE)
				{
					SlotBody[Slot] = INDEX_NONE; // not written by the solver: may be shared by constraints solved at the same time
					continue;
				}
				if (UniqueIdx >= UniqueIdxToBody.Num())
				{
					const int32 OldNum = UniqueIdxToBody.Num();
					const int32 NewNum = FMath::Max(UniqueIdx + 1, FMath::Max(2 * OldNum, 1024));
					UniqueIdxToBody.SetNumUninitialized(NewNum);
					for (int32 Index = OldNum; Index < NewNum; ++Index)
					{
						UniqueIdxToBody[Index] = INDEX_NONE;
					}
				}
				int32& Body = UniqueIdxToBody[UniqueIdx];
				if (Body == INDEX_NONE)
				{
					Body = BodyUniqueIdx.Add(UniqueIdx);
					const FVec3 X = SlotX[Slot];
					BodyPos.Add(X);
					BodyWeight.Add(0);
					Min = Min.ComponentMin(X);
					Max = Max.ComponentMax(X);
				}
				SlotBody[Slot] = Body;
			}
			const int32 NumBodies = BodyUniqueIdx.Num();
			for (const int32 UniqueIdx : BodyUniqueIdx)
			{
				UniqueIdxToBody[UniqueIdx] = INDEX_NONE;
			}
			if (NumBodies < 4 * K)
			{
				return 0;
			}

			// 2. Split axis: the longest extent of the bodies. Each constraint is owned by its lower body on that axis (ties by
			// UniqueIdx), so the cuts balance constraints rather than bodies.
			const FVec3 Extent = Max - Min;
			const int32 Axis = (Extent.X >= Extent.Y) ? ((Extent.X >= Extent.Z) ? 0 : 2) : ((Extent.Y >= Extent.Z) ? 1 : 2);
			BodyKey.SetNumUninitialized(NumBodies);
			for (int32 Body = 0; Body < NumBodies; ++Body)
			{
				BodyKey[Body] = BodyPos[Body][Axis];
			}
			auto Before = [this](const int32 A, const int32 B)
			{
				return (BodyKey[A] < BodyKey[B]) || ((BodyKey[A] == BodyKey[B]) && (BodyUniqueIdx[A] < BodyUniqueIdx[B]));
			};
			int32 NumOwned = 0;
			for (int32 ConstraintIndex = 0; ConstraintIndex < NumConstraints; ++ConstraintIndex)
			{
				const int32 B0 = SlotBody[2 * ConstraintIndex];
				const int32 B1 = SlotBody[2 * ConstraintIndex + 1];
				if ((B0 == INDEX_NONE) && (B1 == INDEX_NONE))
				{
					continue;
				}
				const int32 Owner = (B0 == INDEX_NONE) ? B1 : ((B1 == INDEX_NONE) ? B0 : (Before(B0, B1) ? B0 : B1));
				++BodyWeight[Owner];
				++NumOwned;
			}

			// 3. Bodies in axis order; a body's region is set by the constraints owned before it (deterministic)
			BodyOrder.SetNumUninitialized(NumBodies);
			if (!SortBodiesParallel(NumBodies))
			{
				TRACE_CPUPROFILER_EVENT_SCOPE(Chaos_Regions_SortBodies);
				for (int32 Body = 0; Body < NumBodies; ++Body)
				{
					BodyOrder[Body] = Body;
				}
				Algo::Sort(BodyOrder, Before);
			}
			BodyRegion.SetNumUninitialized(NumBodies);
			int64 Cum = 0;
			for (const int32 Body : BodyOrder)
			{
				BodyRegion[Body] = int32(FMath::Min<int64>(K - 1, (Cum * K) / FMath::Max(1, NumOwned)));
				Cum += BodyWeight[Body];
			}

			// 4. Each constraint's partition: its region (0..K-1), or K (the boundary) when its awake bodies lie in two regions
			const int32 NumPartitions = K + 1;
			PartitionIndices.SetNumUninitialized(NumConstraints);
			Counts.SetNumZeroed(NumPartitions);
			if ((CVars::ChaosSolverParallelPrepare > 0) && (NumConstraints >= FMath::Max(1, CVars::ChaosSolverParallelPrepareMin)))
			{
				// parallel prepare: the same partition per constraint, in parallel chunks; the counts are integer sums of the
				// chunks' counts (exact in any order)
				TRACE_CPUPROFILER_EVENT_SCOPE(Chaos_Regions_AssignParallel);
				constexpr int32 AssignChunk = 1024;
				const int32 NumChunks = FMath::DivideAndRoundUp(NumConstraints, AssignChunk);
				ChunkCounts.SetNumUninitialized(NumChunks * NumPartitions, EAllowShrinking::No);
				PhysicsParallelFor(NumChunks, [this, NumConstraints, NumPartitions, K](const int32 Chunk)
				{
					int32* Row = ChunkCounts.GetData() + Chunk * NumPartitions;
					for (int32 Partition = 0; Partition < NumPartitions; ++Partition)
					{
						Row[Partition] = 0;
					}
					const int32 End = FMath::Min(NumConstraints, (Chunk + 1) * AssignChunk);
					for (int32 ConstraintIndex = Chunk * AssignChunk; ConstraintIndex < End; ++ConstraintIndex)
					{
						const int32 B0 = SlotBody[2 * ConstraintIndex];
						const int32 B1 = SlotBody[2 * ConstraintIndex + 1];
						const int32 R0 = (B0 != INDEX_NONE) ? BodyRegion[B0] : -1;
						const int32 R1 = (B1 != INDEX_NONE) ? BodyRegion[B1] : -1;
						const int32 Partition = ((R0 >= 0) && (R1 >= 0) && (R0 != R1)) ? K : FMath::Max(0, FMath::Max(R0, R1));
						PartitionIndices[ConstraintIndex] = Partition;
						++Row[Partition];
					}
				});
				for (int32 Chunk = 0; Chunk < NumChunks; ++Chunk)
				{
					for (int32 Partition = 0; Partition < NumPartitions; ++Partition)
					{
						Counts[Partition] += ChunkCounts[Chunk * NumPartitions + Partition];
					}
				}
			}
			else
			{
				TRACE_CPUPROFILER_EVENT_SCOPE(Chaos_Regions_Assign);
				for (int32 ConstraintIndex = 0; ConstraintIndex < NumConstraints; ++ConstraintIndex)
				{
					const int32 B0 = SlotBody[2 * ConstraintIndex];
					const int32 B1 = SlotBody[2 * ConstraintIndex + 1];
					const int32 R0 = (B0 != INDEX_NONE) ? BodyRegion[B0] : -1;
					const int32 R1 = (B1 != INDEX_NONE) ? BodyRegion[B1] : -1;
					const int32 Partition = ((R0 >= 0) && (R1 >= 0) && (R0 != R1)) ? K : FMath::Max(0, FMath::Max(R0, R1));
					PartitionIndices[ConstraintIndex] = Partition;
					++Counts[Partition];
				}
			}

			// 5. Stable partition sort of the container's constraints, then the batch table: serial batch 0 = the non-empty regions
			// in parallel, serial batch 1 = the boundary (one task). Batch ends come from the next listed start, so empty partitions
			// are left out.
			PrefixSum.SetNumUninitialized(NumPartitions);
			int32 Start = 0;
			for (int32 Partition = 0; Partition < NumPartitions; ++Partition)
			{
				PrefixSum[Partition] = Start;
				Start += Counts[Partition];
			}
			if (!Container.SortConstraintsByPartitionIndex(PartitionIndices, PrefixSum))
			{
				return 0;
			}
			TArray<int32>& Regions = ConstraintsBatchIndices.AddDefaulted_GetRef();
			for (int32 Region = 0; Region < K; ++Region)
			{
				if (Counts[Region] > 0)
				{
					Regions.Add(PrefixSum[Region]);
				}
			}
			if (Regions.IsEmpty())
			{
				ConstraintsBatchIndices.Pop();
			}
			if (Counts[K] > 0)
			{
				ConstraintsBatchIndices.AddDefaulted_GetRef().Add(PrefixSum[K]);
			}

			if (CVars::Chaos_SolverPartitionManager_RegionsLog > 0)
			{
				static std::atomic<int32> LogCounter{ 0 };
				if ((LogCounter.fetch_add(1) % CVars::Chaos_SolverPartitionManager_RegionsLog) == 0)
				{
					FString Line;
					for (int32 Partition = 0; Partition < NumPartitions; ++Partition)
					{
						Line += FString::Printf(TEXT(" %d"), Counts[Partition]);
					}
					UE_LOG(LogChaos, Log, TEXT("SpatialRegions: %d constraints, %d awake bodies, axis %d, regions+boundary:%s"), NumConstraints, NumBodies, Axis, *Line);
				}
			}
			return ConstraintsBatchIndices.Num();
		}

		void FGreedyConstraintColoring::Reset()
		{
			ConstrainedParticles.Reset();
			BodyIndices.Reset();
			BodyColors.Reset();
			ConstraintColorIndices.Reset();
			CountColors.Reset();
			ColorStartIndices.Reset();
			ConstraintsBatchIndices.Reset();
		}
	}
}