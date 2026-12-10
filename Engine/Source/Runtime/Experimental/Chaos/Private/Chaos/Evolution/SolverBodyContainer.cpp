// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#include "Chaos/Evolution/SolverBodyContainer.h"
#include "Chaos/Particle/ParticleUtilities.h"
#include "HAL/IConsoleManager.h"
#include "Chaos/Framework/Parallel.h"

namespace Chaos
{
	namespace CVars
	{
		// fast body binding: the collision container's AddBodies walks its constraints once (prefetched), keeping each
		// constraint's manifold-point budget and particles for the bind loop, and non-dynamic particles bind through a direct table
		// indexed by UniqueIdx instead of a TMap. Exact: the same FindOrAdd call sequence, so the same solver body indices, order
		// and solver data. 0 = the 5.8.3 code (default).
		bool bChaosSolverFastBodyBinding = false;
		FAutoConsoleVariableRef CVarChaosSolverFastBodyBinding(TEXT("p.Chaos.Solver.FastBodyBinding"), bChaosSolverFastBodyBinding,
			TEXT("1 = bind constraints to solver bodies in one prefetched walk and look non-dynamic particles up in a direct table (exact); 0 = the 5.8.3 code (default). Trades a table sized by the largest particle index for faster binding when containers hold many constraints."));
	}

	inline void UpdateSolverBodyFromParticle(FSolverBody& SolverBody, const FGeometryParticleHandle* Particle, const FReal Dt)
	{
		check(Particle != nullptr);

		SolverBody.Reset();
		SolverBody.SetLevel(0);

		const FPBDRigidParticleHandle* RigidParticle = Particle->CastToRigidParticle();
		const FKinematicGeometryParticleHandle* KinematicParticle = Particle->CastToKinematicParticle();

		if ((RigidParticle != nullptr) && RigidParticle->IsDynamic())
		{
			// Dynamic particle
			SolverBody.SetX(RigidParticle->XCom());
			SolverBody.SetR(RigidParticle->RCom());
			SolverBody.SetP(RigidParticle->PCom());
			SolverBody.SetQ(RigidParticle->QCom());
			SolverBody.SetCoM(RigidParticle->CenterOfMass());
			SolverBody.SetRoM(RigidParticle->RotationOfMass());
			if (!RigidParticle->IsSleeping()) // Awake
			{
				SolverBody.SetV(RigidParticle->GetV());
				SolverBody.SetW(RigidParticle->GetW());
				SolverBody.SetInvM(RigidParticle->InvM());
				SolverBody.SetInvILocal(RigidParticle->ConditionedInvI());
				// Note: SetInvILocal also calculates InvI for dynamic
			}
			else // Sleeping
			{
				// In the solver, we want sleeping particles to behave like kinematics
				// since they do not experience any positional impulse and position correction.
				// Thus, we set velocity, mass, and inertia to zero while using the position and orientation of the rigid particle.
				SolverBody.SetV(FVec3(0));
				SolverBody.SetW(FVec3(0));
				SolverBody.SetInvM(0);
				SolverBody.SetInvILocal(FVec3(0));	// Note: does not set InvI for Kinematic
				SolverBody.SetInvI(FMatrix33(0));
			}
		}
		else
		{
			// Static or kinematic particle
			SolverBody.SetP(Particle->GetX());
			SolverBody.SetQ(Particle->GetR());
			SolverBody.SetCoM(FVec3(0));
			SolverBody.SetRoM(FRotation3::FromIdentity());
			if (KinematicParticle != nullptr)
			{
				// Kinematic particle
				SolverBody.SetX(KinematicParticle->GetX() - KinematicParticle->GetV() * Dt);
				SolverBody.SetR(Particle->GetR());
				if (!KinematicParticle->GetW().IsNearlyZero())
				{
					SolverBody.SetR(FRotation3::IntegrateRotationWithAngularVelocity(KinematicParticle->GetR(), -KinematicParticle->GetW(), Dt));
				}
				SolverBody.SetV(KinematicParticle->GetV());
				SolverBody.SetW(KinematicParticle->GetW());
			}
			else
			{
				SolverBody.SetX(Particle->GetX());
				SolverBody.SetR(Particle->GetR());
				SolverBody.SetV(FVec3(0));
				SolverBody.SetW(FVec3(0));
			}
			SolverBody.SetInvM(0);
			SolverBody.SetInvILocal(FVec3(0));	// Note: does not set InvI for Kinematic
			SolverBody.SetInvI(FMatrix33(0));
		}
	}

	inline void UpdateParticleFromSolverBody(FGeometryParticleHandle* Particle, const FSolverBody& SolverBody)
	{
		check(Particle != nullptr);
		check(SolverBody.IsDynamic());

		// Set the particle state (only dynamics will have changed)
		if (FPBDRigidParticleHandle* RigidParticle = Particle->CastToRigidParticle())
		{
			RigidParticle->SetTransformPQCom(SolverBody.P(), SolverBody.Q());
			RigidParticle->SetV(SolverBody.V());
			RigidParticle->SetW(SolverBody.W());

			// Reset SolverBodyIndex cookie every step - it will be reassigned next step
			RigidParticle->SetSolverBodyIndex(INDEX_NONE);
		}
	}

	int32 FSolverBodyContainer::AddParticle(FGenericParticleHandle InParticle)
	{
		// No array resizing allowed (we want fixed pointers)
		check(Num() < Max());

		// NOTE: New solver body is completely uninitialized
		SolverBodies.Add();
		return Particles.Add(InParticle->Handle());
	}

	void FSolverBodyContainer::FindOrAddBatch(const TArrayView<FGeometryParticleHandle* const> InParticles, TArray<FSolverBody*>& OutBodies)
	{
		// parallel body binding: the exact FindOrAdd sequence. A particle's cookie is read once up front: the cookies this batch sets
		// are only those of dynamic awake particles first added here, and their later appearances in the batch are found in
		// BatchDynamicIndex, as FindOrAdd would find them through the cookie. A cookie set before the batch (another container of the
		// group, or a stale sleeping cookie) is used as is, as FindOrAdd does.
		const int32 Num = InParticles.Num();
		OutBodies.SetNumUninitialized(Num, EAllowShrinking::No);
		BatchCookie.SetNumUninitialized(Num, EAllowShrinking::No);
		BatchUniqueIdx.SetNumUninitialized(Num, EAllowShrinking::No);
		BatchDynamic.SetNumUninitialized(Num, EAllowShrinking::No);
		constexpr int32 ReadChunk = 512;
		const int32 NumReadChunks = FMath::DivideAndRoundUp(Num, ReadChunk);
		PhysicsParallelFor(NumReadChunks, [this, &InParticles, Num](const int32 ChunkIndex)
		{
			const int32 End = FMath::Min(Num, (ChunkIndex + 1) * ReadChunk);
			for (int32 Slot = ChunkIndex * ReadChunk; Slot < End; ++Slot)
			{
				const FGenericParticleHandle Particle(InParticles[Slot]);
				BatchCookie[Slot] = Particle->SolverBodyIndex();
				BatchUniqueIdx[Slot] = Particle->UniqueIdx().Idx;
				BatchDynamic[Slot] = (Particle->IsDynamic() && !Particle->IsSleeping()) ? 1 : 0;
			}
		});

		auto Grow = [](TArray<int32>& Table, const int32 Index)
		{
			if (Index >= Table.Num())
			{
				const int32 OldNum = Table.Num();
				const int32 NewNum = FMath::Max(Index + 1, FMath::Max(2 * OldNum, 1024));
				Table.SetNumUninitialized(NewNum);
				for (int32 Entry = OldNum; Entry < NewNum; ++Entry)
				{
					Table[Entry] = INDEX_NONE;
				}
			}
		};
		for (int32 Slot = 0; Slot < Num; ++Slot)
		{
			int32 ItemIndex = BatchCookie[Slot];
			const int32 UniqueIdx = BatchUniqueIdx[Slot];
			if (ItemIndex == INDEX_NONE)
			{
				if (UniqueIdx < 0 || !CVars::bChaosSolverFastBodyBinding)
				{
					OutBodies[Slot] = FindOrAdd(InParticles[Slot]); // the general path (it reads the cookie again)
					continue;
				}
				TArray<int32>& Table = BatchDynamic[Slot] ? BatchDynamicIndex : UniqueIdxToIndex;
				Grow(Table, UniqueIdx);
				int32& Entry = Table[UniqueIdx];
				if (Entry != INDEX_NONE)
				{
					ItemIndex = Entry;
				}
				else
				{
					check(!bLocked);
					ItemIndex = AddParticle(InParticles[Slot]);
					Entry = ItemIndex;
					if (BatchDynamic[Slot])
					{
						FGenericParticleHandle(InParticles[Slot])->SetSolverBodyIndex(ItemIndex);
						BatchDynamicBound.Add(UniqueIdx);
					}
					else
					{
						BoundUniqueIdx.Add(UniqueIdx);
					}
				}
			}
			check(ItemIndex < SolverBodies.Num());
			OutBodies[Slot] = &SolverBodies[ItemIndex];
		}
		for (const int32 UniqueIdx : BatchDynamicBound)
		{
			BatchDynamicIndex[UniqueIdx] = INDEX_NONE;
		}
		BatchDynamicBound.Reset();
	}

	FSolverBody* FSolverBodyContainer::FindOrAdd(FGenericParticleHandle InParticle)
	{
		// For dynamic bodies, we store a cookie on the Particle that holds the solver body index
		// For kinematics we cannot do this because the kinematic may be in multiple islands and 
		// would require a different index for each island, so we use a local map instead. 
		int32 ItemIndex = InParticle->SolverBodyIndex();
	
		if (ItemIndex == INDEX_NONE)
		{
			// NOTE: IsDynamic() is true whether the particle is awake or asleep.
			// The SolverBodyIndex() for sleeping particles does not seem to be reset at each tick.
			// As a workaround, we use the same procedure as kinematic particles to make sure it is persistent.
			if (InParticle->IsDynamic() && !InParticle->IsSleeping())
			{
				// First time we have seen this particle, so add it
				check(!bLocked);
				ItemIndex = AddParticle(InParticle);
				InParticle->SetSolverBodyIndex(ItemIndex);
			}
			else if (CVars::bChaosSolverFastBodyBinding && (InParticle->UniqueIdx().Idx >= 0)) // Not Dynamic: direct table
			{
				// fast body binding: the same first-appearance assignment as the map below, without hashing. The table grows to the
				// largest UniqueIdx seen (never shrinks); Reset clears only the slots set this tick.
				const int32 UniqueIdx = InParticle->UniqueIdx().Idx;
				if (UniqueIdx >= UniqueIdxToIndex.Num())
				{
					const int32 OldNum = UniqueIdxToIndex.Num();
					const int32 NewNum = FMath::Max(UniqueIdx + 1, FMath::Max(2 * OldNum, 1024));
					UniqueIdxToIndex.SetNumUninitialized(NewNum);
					for (int32 Index = OldNum; Index < NewNum; ++Index)
					{
						UniqueIdxToIndex[Index] = INDEX_NONE;
					}
				}
				int32& Slot = UniqueIdxToIndex[UniqueIdx];
				if (Slot != INDEX_NONE)
				{
					ItemIndex = Slot;
				}
				else
				{
					// First time we have seen this particle, so add it
					check(!bLocked);
					ItemIndex = AddParticle(InParticle);
					Slot = ItemIndex;
					BoundUniqueIdx.Add(UniqueIdx);
				}
			}
			else // Not Dynamic
			{
				int32* ItemIndexPtr = ParticleToIndexMap.Find(InParticle);
				if (ItemIndexPtr != nullptr)
				{
					ItemIndex = *ItemIndexPtr;
				}
				else
				{
					// First time we have seen this particle, so add it
					check(!bLocked);
					ItemIndex = AddParticle(InParticle);
					ParticleToIndexMap.Add(InParticle, ItemIndex);
				}
			}			
		}
	
		check(ItemIndex != INDEX_NONE);
		check(ItemIndex < SolverBodies.Num());
		
		FSolverBody* SolverBody = &SolverBodies[ItemIndex];

		return SolverBody;
	}

	void FSolverBodyContainer::GatherInput(const FReal Dt, const int32 BeginIndex, const int32 EndIndex)
	{
		check((BeginIndex >= 0) && (BeginIndex <= EndIndex));
		check((EndIndex >= 0) && (EndIndex <= SolverBodies.Num()));

		for (int32 SolverBodyIndex = BeginIndex; SolverBodyIndex < EndIndex; ++SolverBodyIndex)
		{
			UpdateSolverBodyFromParticle(SolverBodies[SolverBodyIndex], Particles[SolverBodyIndex], Dt);
		}
	}

	void FSolverBodyContainer::ScatterOutput(const int32 BeginIndex, const int32 EndIndex)
	{
		check((BeginIndex >= 0) && (BeginIndex <= EndIndex));
		check((EndIndex >= 0) && (EndIndex <= Num()));

		for (int32 SolverBodyIndex = BeginIndex; SolverBodyIndex < EndIndex; ++SolverBodyIndex)
		{
			if (SolverBodies[SolverBodyIndex].IsDynamic())
			{
				SolverBodies[SolverBodyIndex].ApplyCorrections();
				UpdateParticleFromSolverBody(Particles[SolverBodyIndex], SolverBodies[SolverBodyIndex]);
			}
		}
	}

	void FSolverBodyContainer::SetImplicitVelocities(FReal Dt)
	{
		for (FSolverBody& SolverBody : SolverBodies)
		{
			SolverBody.SetImplicitVelocity(Dt);
		}
	}

	void FSolverBodyContainer::ApplyCorrections()
	{
		for (FSolverBody& SolverBody : SolverBodies)
		{
			SolverBody.ApplyCorrections();
		}
	}

	void FSolverBodyContainer::UpdateRotationDependentState()
	{
		for (FSolverBody& SolverBody : SolverBodies)
		{
			SolverBody.UpdateRotationDependentState();
		}
	}

}