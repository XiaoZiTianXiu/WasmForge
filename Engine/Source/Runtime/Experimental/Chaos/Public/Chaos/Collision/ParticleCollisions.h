// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "CoreMinimal.h"
#include "Chaos/Core.h"

#include "Chaos/Collision/CollisionVisitor.h"
#include "Chaos/ParticleHandleFwd.h"

// The per-particle midphase key index (p.Chaos.Collision.MidPhaseIndexThreshold) is
// compiled only when a target defines UE59_CHAOS_MIDPHASE_INDEX=1; by default FParticleCollisions keeps 5.8's layout.
#ifndef UE59_CHAOS_MIDPHASE_INDEX
#define UE59_CHAOS_MIDPHASE_INDEX 0
#endif

namespace Chaos
{
	class FParticlePairMidPhase;

	/**
	 * @brief Knows about all the collisions detectors associated with a particular particle.
	 * Used when particles are destroyed to remove perisstent collisions from the system, or
	 * when Islands are woken to restore the collisions.
	 * 
	*/
	class FParticleCollisions
	{
	public:
		// In a mostly stationary scene the choice of container doesn't matter much. In a highly dynamic
		// scene it matters a lot. This was tested with TMap, TSortedMap, and TArray. TArray was better in all cases.
		// We store the list of overlapping particle pairs for every particle. This list can get quite
		// large for world objects. We need to make sure that Add / Remove are not O(N).
		// We also search this list to find an existing MidPhase for a specific particle pair. However
		// we always search the particle with the fewest overlaps, which will be a dynamic particle
		// that should not have too many contacts. 
		using FContainerType = TArray<TPair<uint64, FParticlePairMidPhase*>>;

		CHAOS_API FParticleCollisions();
		CHAOS_API ~FParticleCollisions();

		inline int32 Num() const 
		{ 
			return MidPhases.Num();
		}

		/**
		 * @brief Clear the list of midphases. Only for use in shutdown.
		*/
		inline void Reset()
		{
			MidPhases.Reset();
#if UE59_CHAOS_MIDPHASE_INDEX
			MidPhaseIndex.Reset();
			bHasMidPhaseIndex = false;
			bMidPhaseIndexSuppressed = false;
#endif // UE59_CHAOS_MIDPHASE_INDEX
		}

		/**
		 * @brief Add a mid phase to the list
		 * We are passing the particle and midphase here rather than just the key because we store a cookie
		 * on the midphase that we want to retrieve, and it has one cookie per particle. 
		 * This could probably be cleaned up a bit...
		*/
		CHAOS_API void AddMidPhase(FGeometryParticleHandle* InParticle, FParticlePairMidPhase* InMidPhase);

		/**
		 * @brief Remove a mid phase
		*/
		CHAOS_API void RemoveMidPhase(FGeometryParticleHandle* InParticle, FParticlePairMidPhase* InMidPhase);

		/**
		 * @brief Get a midphase by its index
		 */
		inline FParticlePairMidPhase* GetMidPhase(const int32 InIndex)
		{
			if (MidPhases.IsValidIndex(InIndex))
			{
				return MidPhases[InIndex].Value;
			}
			return nullptr;
		}

		/**
		 * @brief Find the mid phase with the matching key
		 * @param InKey The internal key from a FCollisionParticlePairKey
		 * @todo(chaos): we should use FCollisionParticlePairKey here
		*/
		inline FParticlePairMidPhase* FindMidPhase(const uint64 InKey)
		{
			// midphase key index: a long list has a key index (see AddMidPhase). It exists only while every key in the
			// list is unique, so it returns the entry the scan below would return (the only one with the key).
#if UE59_CHAOS_MIDPHASE_INDEX
			if (bHasMidPhaseIndex)
			{
				const int32* IndexPtr = MidPhaseIndex.Find(InKey);
				return (IndexPtr != nullptr) ? MidPhases[*IndexPtr].Value : nullptr;
			}
#endif // UE59_CHAOS_MIDPHASE_INDEX

			for (int32 Index = 0; Index < MidPhases.Num(); ++Index)
			{
				if (MidPhases[Index].Key == InKey)
				{
					return MidPhases[Index].Value;
				}
			}
			return nullptr;
		}

		/**
		 * @brief Visit all of the midphases on the particle and call the specified function
		 * @tparam TLambda visitor type with signature ECollisionVisitorResult(FParticlePairMidPhase&)
		 *
		 * @note Do not call RemoveMidPhase from the visitor
		*/
		template<typename TLambda>
		inline ECollisionVisitorResult VisitMidPhases(const TLambda& Lambda);

		/**
		 * @brief Visit all of the midphases on the particle and call the specified function
		 * @tparam TLambda visitor type with signature void(const FParticlePairMidPhase&)
		 * 
		 * @note Do not call RemoveMidPhase from the visitor
		*/
		template<typename TLambda>
		inline ECollisionVisitorResult VisitConstMidPhases(const TLambda& Lambda) const;

		/**
		 * @brief Visit all the collisions on this particle
		 * @tparam TLambda visitor type with signature void(FPBDCollisionConstraint&)
		 * 
		 * @note do not delete constraint from the lambda. You may disable them though.
		*/
		template<typename TLambda>
		inline ECollisionVisitorResult VisitCollisions(const TLambda& Visitor, const ECollisionVisitorFlags VisitFlags = ECollisionVisitorFlags::VisitDefault);

		/**
		 * @brief Visit all the collisions on this particle
		 * @tparam TLambda visitor type with signature void(const FPBDCollisionConstraint&)
		 * 
		 * @note do not delete constraint from the lambda. You may disable them though.
		*/
		template<typename TLambda>
		inline ECollisionVisitorResult VisitConstCollisions(const TLambda& Visitor, const ECollisionVisitorFlags VisitFlags = ECollisionVisitorFlags::VisitDefault) const;

	private:
#if UE59_CHAOS_MIDPHASE_INDEX
		// midphase key index
		void BuildMidPhaseIndex();
		void ClearMidPhaseIndex();
#endif // UE59_CHAOS_MIDPHASE_INDEX

		FContainerType MidPhases;

		// midphase key index: key -> index in MidPhases, kept while the list has at least
		// p.Chaos.Collision.MidPhaseIndexThreshold entries (0 = never, the engine's linear scan) and no two entries share a key.
		// Written only by AddMidPhase, RemoveMidPhase and Reset (serial phases, as the list itself); read by FindMidPhase.
#if UE59_CHAOS_MIDPHASE_INDEX
		TMap<uint64, int32> MidPhaseIndex;
		bool bHasMidPhaseIndex = false;
		// Two entries shared a key: no index until the list is shorter than the threshold again
		bool bMidPhaseIndexSuppressed = false;
#endif // UE59_CHAOS_MIDPHASE_INDEX
	};

}
