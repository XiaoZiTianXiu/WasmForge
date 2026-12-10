// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#include "Chaos/Collision/ParticleCollisions.h"
#include "Chaos/Collision/CollisionConstraintAllocator.h"
#include "Chaos/Collision/ParticlePairMidPhase.h"
#include "Chaos/ParticleHandle.h"
#include "Chaos/PBDCollisionConstraints.h"

namespace Chaos
{
#if UE59_CHAOS_MIDPHASE_INDEX
	namespace CVars
	{
		// midphase key index: a particle whose midphase
		// list reaches this many entries gets a key index, so the broad phase's lookup of a pair's midphase
		// (FCollisionContextAllocator::GetMidPhase -> FParticleCollisions::FindMidPhase) is a hash lookup instead of a scan of the list.
		// 0 = off: the engine's linear scan. The index is dropped below half the threshold and whenever two entries share a key, so a
		// lookup returns exactly what the scan returns.
		int32 ChaosMidPhaseIndexThreshold = 0;
		FAutoConsoleVariableRef CVarChaosMidPhaseIndexThreshold(TEXT("p.Chaos.Collision.MidPhaseIndexThreshold"), ChaosMidPhaseIndexThreshold,
			TEXT("A particle with at least this many midphases indexes them by key for FindMidPhase (0 = off, the engine's linear scan). Exact: the same midphase is found. Trades a key map per indexed particle for faster lookups on particles with long midphase lists."));
	}
#endif // UE59_CHAOS_MIDPHASE_INDEX

	FParticleCollisions::FParticleCollisions()
	{
	}

	FParticleCollisions::~FParticleCollisions()
	{
	}

	void FParticleCollisions::AddMidPhase(FGeometryParticleHandle* InParticle, FParticlePairMidPhase* InMidPhase)
	{
		// Double add?
		check(InMidPhase->GetParticleCollisionsIndex(InParticle) == INDEX_NONE);

		const int32 Index = MidPhases.Emplace(typename FContainerType::ElementType(InMidPhase->GetKey().GetKey(), InMidPhase));

		// Set the cookie for the midphase for fast removal
		InMidPhase->SetParticleCollisionsIndex(InParticle, Index);

#if UE59_CHAOS_MIDPHASE_INDEX
		// midphase key index: keep the key index, or build it once the list is long enough
		const int32 Threshold = CVars::ChaosMidPhaseIndexThreshold;
		if (bHasMidPhaseIndex)
		{
			if (Threshold <= 0)
			{
				ClearMidPhaseIndex();
			}
			else
			{
				const int32& IndexedAt = MidPhaseIndex.FindOrAdd(MidPhases[Index].Key, Index);
				if (IndexedAt != Index)
				{
					// Another entry has this key: the scan returns the first of them, so fall back to the scan
					ClearMidPhaseIndex();
					bMidPhaseIndexSuppressed = true;
				}
			}
		}
		else if ((Threshold > 0) && !bMidPhaseIndexSuppressed && (MidPhases.Num() >= Threshold))
		{
			BuildMidPhaseIndex();
		}
#endif // UE59_CHAOS_MIDPHASE_INDEX
	}

#if UE59_CHAOS_MIDPHASE_INDEX

	void FParticleCollisions::BuildMidPhaseIndex()
	{
		MidPhaseIndex.Reset();
		MidPhaseIndex.Reserve(MidPhases.Num());
		for (int32 Index = 0; Index < MidPhases.Num(); ++Index)
		{
			const int32& IndexedAt = MidPhaseIndex.FindOrAdd(MidPhases[Index].Key, Index);
			if (IndexedAt != Index)
			{
				ClearMidPhaseIndex();
				bMidPhaseIndexSuppressed = true;
				return;
			}
		}
		bHasMidPhaseIndex = true;
	}

	void FParticleCollisions::ClearMidPhaseIndex()
	{
		MidPhaseIndex.Empty();
		bHasMidPhaseIndex = false;
	}
#endif // UE59_CHAOS_MIDPHASE_INDEX

	void FParticleCollisions::RemoveMidPhase(FGeometryParticleHandle* InParticle, FParticlePairMidPhase* InMidPhase)
	{
		// Retrieve the cookie from the midphase
		const int32 Index = InMidPhase->GetParticleCollisionsIndex(InParticle);

		// Double remove?
		check(Index != INDEX_NONE);
		
#if UE59_CHAOS_MIDPHASE_INDEX
		const uint64 RemovedKey = MidPhases[Index].Key;
#endif // UE59_CHAOS_MIDPHASE_INDEX
		MidPhases.RemoveAtSwap(Index);
		InMidPhase->SetParticleCollisionsIndex(InParticle, INDEX_NONE);

		// Update the cookie of the midphase that moved
		if (Index < MidPhases.Num())
		{
			MidPhases[Index].Value->SetParticleCollisionsIndex(InParticle, Index);
		}

#if UE59_CHAOS_MIDPHASE_INDEX
		// midphase key index: the key index follows the swap (the keys are unique while it exists)
		const int32 Threshold = CVars::ChaosMidPhaseIndexThreshold;
		if (bHasMidPhaseIndex)
		{
			if ((Threshold <= 0) || (MidPhases.Num() < Threshold / 2))
			{
				ClearMidPhaseIndex();
			}
			else
			{
				MidPhaseIndex.Remove(RemovedKey);
				if (Index < MidPhases.Num())
				{
					MidPhaseIndex.FindChecked(MidPhases[Index].Key) = Index;
				}
			}
		}
		if (bMidPhaseIndexSuppressed && (MidPhases.Num() < Threshold))
		{
			// Shorter than the threshold again: the next build checks the keys afresh
			bMidPhaseIndexSuppressed = false;
		}
#endif // UE59_CHAOS_MIDPHASE_INDEX
	}

}