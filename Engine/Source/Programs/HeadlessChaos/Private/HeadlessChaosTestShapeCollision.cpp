// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "HeadlessChaos.h"
#include "HeadlessChaosTestUtility.h"

#include "ChaosSolversModule.h"
#include "Chaos/ParticleHandle.h"
#include "Chaos/ImplicitObjectUnion.h"
#include "PhysicsProxy/PhysicsProxies.h"
#include "Chaos/Box.h"

namespace ChaosTest
{
	using namespace Chaos;

	// A push that disables only the last shape of a particle whose other shapes still collide must
	// keep HasCollision (and the particle in the acceleration structure). Before the fix, FDirtySet::AddShape padded the dirty
	// shape list up to the last shape, PushToPhysicsStateImp then skipped its pass over every shape, and HasCollision went false.
	GTEST_TEST(ShapeCollisionTests, DisablingTheLastShapeKeepsHasCollision)
	{
		FChaosSolversModule* Module = FChaosSolversModule::GetModule();
		const float AsyncDt = -1.0f;
		FPBDRigidsSolver* Solver = Module->CreateSolver(nullptr, AsyncDt, EThreadingMode::SingleThread, TEXT("Shape collision filter test"));
		ChaosTest::InitSolverSettings(Solver);

		const FVec3 HalfExtents(1.0, 1.0, 1.0);
		TArray<FImplicitObjectPtr> Boxes;
		Boxes.Emplace(new FImplicitBox3(-HalfExtents, HalfExtents));
		Boxes.Emplace(new FImplicitBox3(-HalfExtents, HalfExtents));
		FImplicitObjectPtr Union(new FImplicitObjectUnion(MoveTemp(Boxes)));

		FSingleParticlePhysicsProxy* Proxy = FSingleParticlePhysicsProxy::Create(TPBDRigidParticle<FReal, 3>::CreateParticle());
		FRigidBodyHandle_External& ParticleGT = Proxy->GetGameThreadAPI();
		ParticleGT.SetGeometry(Union);
		ParticleGT.SetX(FVec3(0));
		ParticleGT.SetR(FRotation3::Identity);
		ParticleGT.SetM(1.0);
		ParticleGT.SetInvM(1.0f);
		ParticleGT.SetObjectState(EObjectStateType::Kinematic);
		Solver->RegisterObject(Proxy);

		const float Dt = 1 / 60.0f;
		auto Step = [Solver, Dt]()
		{
			Solver->AdvanceAndDispatch_External(Dt);
			Solver->UpdateGameThreadStructures();
			Solver->SyncEvents_GameThread();
		};
		Step();

		ASSERT_EQ(ParticleGT.ShapesArray().Num(), 2);
		ASSERT_NE(Proxy->GetHandle_LowLevel(), nullptr);
		EXPECT_TRUE(Proxy->GetHandle_LowLevel()->HasCollision());

		// Disable the last shape only: shape 0 still collides
		ParticleGT.SetShapeSimCollisionEnabled(1, false);
		ParticleGT.SetShapeQueryCollisionEnabled(1, false);
		Step();
		EXPECT_TRUE(Proxy->GetHandle_LowLevel()->HasCollision());

		// Disable shape 0 too: nothing collides any more
		ParticleGT.SetShapeSimCollisionEnabled(0, false);
		ParticleGT.SetShapeQueryCollisionEnabled(0, false);
		Step();
		EXPECT_FALSE(Proxy->GetHandle_LowLevel()->HasCollision());

		Solver->UnregisterObject(Proxy);
		Module->DestroySolver(Solver);
	}
}
