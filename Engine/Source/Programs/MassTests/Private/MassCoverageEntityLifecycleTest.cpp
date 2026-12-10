// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MassEntityLLTFixture.h"
#include "MassEntityLLTTypes.h"
#include "MassEntityManager.h"
#include "MassEntityView.h"

#include "TestHarness.h"

UE_DISABLE_OPTIMIZATION_SHIP

namespace UE::Mass::LLT
{

// Entity lifecycle & FMassEntityView edge cases.
//
// State matrix being pinned:
//
//   |                            | IsEntityValid | IsEntityActive | IsEntityReserved |
//   |----------------------------|---------------|----------------|------------------|
//   | Default-constructed handle |     false     |     false      |     UNSAFE       |
//   | Reserved (not built)       |     true      |     false      |     true         |
//   | Built (Create or R+B)      |     true      |     true       |     false        |
//   | Destroyed                  |     false     |     UNSAFE     |     UNSAFE       |
//   | Released reservation       |     false     |     UNSAFE     |     UNSAFE       |
//
// Asymmetric precondition contract - documented misuse hazard:
//   * IsEntityValid  - safe for any handle (returns false on invalid input).
//   * IsEntityActive - safe (early-returns false when Index is the invalid sentinel).
//                      For destroyed/released entities the Index is non-sentinel,
//                      so we only call this on handles we still believe in.
//   * IsEntityReserved / IsEntityBuilt - call CheckIfEntityIsValid() FIRST and
//                      assert out on invalid handles. ONLY call these once
//                      IsEntityValid() has confirmed validity. Tests below avoid
//                      them on dead handles.
//
// Plus a handful of FMassEntityView edge cases:
//
//   * TryMakeView on default / destroyed / reserved-not-built handles.
//   * HasFragment / GetFragmentDataPtr for fragments NOT in the archetype.
//   * HasTag for tags NOT on the entity.
//   * operator== for views of the same entity.
//
// And the classic ECS recycling pitfall: after destruction, the original
// handle MUST NOT validate - even if a freshly-created entity reused the
// same Index slot. SerialNumber bumping is the contract that protects
// against silent stale-handle access; pinning it here.

// State-matrix tests

TEST_CASE_METHOD(FMassLLTEntityFixture, "Mass.Coverage.Lifecycle.DefaultHandleStates", "[Mass][Coverage][Lifecycle]")
{
	REQUIRE(EntityManager);

	const FMassEntityHandle Default;
	INFO("Default handle is not valid");
	CHECK_FALSE(EntityManager->IsEntityValid(Default));
	INFO("Default handle is not active");
	CHECK_FALSE(EntityManager->IsEntityActive(Default));
	// Note: IsEntityReserved/IsEntityBuilt are NOT safe to call on a default
	// handle - they assert via CheckIfEntityIsValid().
}

TEST_CASE_METHOD(FMassLLTEntityFixture, "Mass.Coverage.Lifecycle.ReservedNotBuilt", "[Mass][Coverage][Lifecycle]")
{
	REQUIRE(EntityManager);

	const FMassEntityHandle Reserved = EntityManager->ReserveEntity();
	INFO("Reserved handle is valid");
	CHECK(EntityManager->IsEntityValid(Reserved));
	INFO("Reserved handle is not active");
	CHECK_FALSE(EntityManager->IsEntityActive(Reserved));
	INFO("Reserved handle is reserved");
	CHECK(EntityManager->IsEntityReserved(Reserved));

	// Cleanup so TearDown doesn't see leaks.
	EntityManager->ReleaseReservedEntity(Reserved);
}

TEST_CASE_METHOD(FMassLLTEntityFixture, "Mass.Coverage.Lifecycle.BuiltViaCreateEntity", "[Mass][Coverage][Lifecycle]")
{
	REQUIRE(EntityManager);

	const FMassEntityHandle Entity = EntityManager->CreateEntity(IntsArchetype);
	INFO("Built handle is valid");
	CHECK(EntityManager->IsEntityValid(Entity));
	INFO("Built handle is active");
	CHECK(EntityManager->IsEntityActive(Entity));
	INFO("Built handle is not reserved");
	CHECK_FALSE(EntityManager->IsEntityReserved(Entity));

	EntityManager->DestroyEntity(Entity);
}

TEST_CASE_METHOD(FMassLLTEntityFixture, "Mass.Coverage.Lifecycle.BuiltViaReserveAndBuild", "[Mass][Coverage][Lifecycle]")
{
	REQUIRE(EntityManager);

	const FMassEntityHandle Entity = EntityManager->ReserveEntity();
	EntityManager->BuildEntity(Entity, IntsArchetype);
	INFO("Reserved+Built handle is valid");
	CHECK(EntityManager->IsEntityValid(Entity));
	INFO("Reserved+Built handle is active");
	CHECK(EntityManager->IsEntityActive(Entity));
	INFO("Reserved+Built handle is not reserved");
	CHECK_FALSE(EntityManager->IsEntityReserved(Entity));

	EntityManager->DestroyEntity(Entity);
}

TEST_CASE_METHOD(FMassLLTEntityFixture, "Mass.Coverage.Lifecycle.DestroyInvalidatesHandle", "[Mass][Coverage][Lifecycle]")
{
	REQUIRE(EntityManager);

	const FMassEntityHandle Entity = EntityManager->CreateEntity(IntsArchetype);
	INFO("Pre-destroy: handle is valid");
	CHECK(EntityManager->IsEntityValid(Entity));

	EntityManager->DestroyEntity(Entity);

	INFO("Post-destroy: handle is not valid");
	CHECK_FALSE(EntityManager->IsEntityValid(Entity));
	// IsEntityActive/IsEntityReserved/IsEntityBuilt all become unsafe once
	// the handle goes invalid (the latter two assert; the former is safe
	// by impl today but the contract guarantees nothing for stale handles,
	// so we don't lean on it).
}

TEST_CASE_METHOD(FMassLLTEntityFixture, "Mass.Coverage.Lifecycle.ReleaseReservedInvalidatesHandle", "[Mass][Coverage][Lifecycle]")
{
	REQUIRE(EntityManager);

	const FMassEntityHandle Reserved = EntityManager->ReserveEntity();
	INFO("Pre-release: handle is valid");
	CHECK(EntityManager->IsEntityValid(Reserved));

	EntityManager->ReleaseReservedEntity(Reserved);

	INFO("Post-release: handle is not valid");
	CHECK_FALSE(EntityManager->IsEntityValid(Reserved));
}

TEST_CASE_METHOD(FMassLLTEntityFixture, "Mass.Coverage.Lifecycle.InvalidHandleSafePredicates", "[Mass][Coverage][Lifecycle]")
{
	REQUIRE(EntityManager);

	// Pin the documented contract:
	//   IsEntityValid  - always safe.
	//   IsEntityActive - always safe (returns false for invalid sentinel index).
	// We deliberately do NOT call IsEntityReserved or IsEntityBuilt here -
	// those assert via CheckIfEntityIsValid.

	const FMassEntityHandle Default;
	INFO("Default: valid");
	CHECK_FALSE(EntityManager->IsEntityValid(Default));
	INFO("Default: active");
	CHECK_FALSE(EntityManager->IsEntityActive(Default));

	// SerialNumber-mismatch path: real Index but wrong serial. This
	// exercises the SN gate inside IsEntityValid, not just the
	// out-of-range Index gate.
	const FMassEntityHandle Live = EntityManager->CreateEntity(IntsArchetype);
	const FMassEntityHandle ForgedSN(Live.Index, Live.SerialNumber + 1);
	INFO("Live Index, wrong SerialNumber: valid");
	CHECK_FALSE(EntityManager->IsEntityValid(ForgedSN));
	INFO("Live Index, wrong SerialNumber: active");
	CHECK_FALSE(EntityManager->IsEntityActive(ForgedSN));

	// Out-of-range probes: an Index well beyond anything the manager
	// has allocated. Both gates should still report false safely.
	const FMassEntityHandle FarOutOfRange(0x7FFF'FFFE, 0xDEAD);
	INFO("Out-of-range Index: valid");
	CHECK_FALSE(EntityManager->IsEntityValid(FarOutOfRange));
	INFO("Out-of-range Index: active");
	CHECK_FALSE(EntityManager->IsEntityActive(FarOutOfRange));

	EntityManager->DestroyEntity(Live);
}

// Recycling: destroy + recreate must NOT make stale handles look valid

TEST_CASE_METHOD(FMassLLTEntityFixture, "Mass.Coverage.Lifecycle.RecyclingDoesNotRevalidateStaleHandle", "[Mass][Coverage][Lifecycle]")
{
	REQUIRE(EntityManager);

	// Snapshot handle, destroy entity, then create a batch of new
	// entities - at least one will land on the recycled slot if
	// recycling kicks in. If SerialNumber bumping is broken, the
	// snapshot handle would suddenly start validating again.
	const FMassEntityHandle Original = EntityManager->CreateEntity(IntsArchetype);
	const int32 OriginalIndex = Original.Index;
	const int32 OriginalSerial = Original.SerialNumber;

	EntityManager->DestroyEntity(Original);
	INFO("Snapshot is invalid right after destroy");
	CHECK_FALSE(EntityManager->IsEntityValid(Original));

	// Force-recycle by spawning enough entities that the slot must
	// have been reused at least once.
	TArray<FMassEntityHandle> Replacements;
	EntityManager->BatchCreateEntities(IntsArchetype, /*Count=*/16, Replacements);

	// LIFO free-list policy means the very first replacement lands on
	// the recycled slot. Pin both halves of the contract:
	//   1. some replacement landed on OriginalIndex (recycling fired);
	//   2. its SerialNumber differs from OriginalSerial (bump worked).
	// And independently:
	//   3. the original handle still doesn't validate.
	bool bSlotWasRecycled = false;
	for (const FMassEntityHandle& Replacement : Replacements)
	{
		if (Replacement.Index == OriginalIndex)
		{
			bSlotWasRecycled = true;
			INFO("Recycled slot has bumped SerialNumber");
			CHECK(Replacement.SerialNumber != OriginalSerial);
			INFO("Replacement validates");
			CHECK(EntityManager->IsEntityValid(Replacement));
		}
	}
	INFO("Recycling fired (free-list is LIFO)");
	CHECK(bSlotWasRecycled);
	INFO("Snapshot stays invalid after recreation");
	CHECK_FALSE(EntityManager->IsEntityValid(Original));

	EntityManager->BatchDestroyEntities(Replacements);
}

// FMassEntityView edge cases

TEST_CASE_METHOD(FMassLLTEntityFixture, "Mass.Coverage.EntityView.DefaultConstructedIsUnset", "[Mass][Coverage][EntityView]")
{
	const FMassEntityView View;
	INFO("Default-constructed view is not set");
	CHECK_FALSE(View.IsSet());
	INFO("Default-constructed view is not valid");
	CHECK_FALSE(View.IsValid());
	INFO("Default-constructed view's GetEntity is default handle");
	CHECK(View.GetEntity() == FMassEntityHandle());
}

TEST_CASE_METHOD(FMassLLTEntityFixture, "Mass.Coverage.EntityView.TryMakeViewOnDefaultHandle", "[Mass][Coverage][EntityView]")
{
	REQUIRE(EntityManager);

	const FMassEntityHandle Default;
	const FMassEntityView View = FMassEntityView::TryMakeView(*EntityManager, Default);
	INFO("View of default handle is unset");
	CHECK_FALSE(View.IsSet());
}

TEST_CASE_METHOD(FMassLLTEntityFixture, "Mass.Coverage.EntityView.TryMakeViewOnDestroyedEntity", "[Mass][Coverage][EntityView]")
{
	REQUIRE(EntityManager);

	const FMassEntityHandle Entity = EntityManager->CreateEntity(IntsArchetype);
	EntityManager->DestroyEntity(Entity);

	const FMassEntityView View = FMassEntityView::TryMakeView(*EntityManager, Entity);
	INFO("View of destroyed entity is unset");
	CHECK_FALSE(View.IsSet());
}

TEST_CASE_METHOD(FMassLLTEntityFixture, "Mass.Coverage.EntityView.TryMakeViewOnValidEntity", "[Mass][Coverage][EntityView]")
{
	REQUIRE(EntityManager);

	const FMassEntityHandle Entity = EntityManager->CreateEntity(IntsArchetype);

	const FMassEntityView View = FMassEntityView::TryMakeView(*EntityManager, Entity);
	INFO("View of built entity is set");
	CHECK(View.IsSet());
	INFO("View round-trips the handle via GetEntity");
	CHECK(View.GetEntity() == Entity);

	EntityManager->DestroyEntity(Entity);
}

TEST_CASE_METHOD(FMassLLTEntityFixture, "Mass.Coverage.EntityView.HasFragmentNegativesAndPositives", "[Mass][Coverage][EntityView]")
{
	REQUIRE(EntityManager);

	// IntsArchetype has FTestFragment_Int but NOT FTestFragment_Float.
	const FMassEntityHandle Entity = EntityManager->CreateEntity(IntsArchetype);
	const FMassEntityView View(*EntityManager, Entity);

	INFO("HasFragment(in-archetype)     is true");
	CHECK(View.HasFragment<FTestFragment_Int>());
	INFO("HasFragment(not-in-archetype) is false");
	CHECK_FALSE(View.HasFragment<FTestFragment_Float>());

	// GetFragmentDataPtr returns nullptr for fragments not in the archetype
	// (rather than asserting - that's what GetFragmentData does).
	FTestFragment_Int*   PresentPtr = View.GetFragmentDataPtr<FTestFragment_Int>();
	FTestFragment_Float* AbsentPtr  = View.GetFragmentDataPtr<FTestFragment_Float>();
	INFO("GetFragmentDataPtr returns non-null when fragment is present");
	CHECK(PresentPtr != nullptr);
	INFO("GetFragmentDataPtr returns nullptr when fragment is absent");
	CHECK(AbsentPtr == nullptr);

	EntityManager->DestroyEntity(Entity);
}

TEST_CASE_METHOD(FMassLLTEntityFixture, "Mass.Coverage.EntityView.HasTagNegative", "[Mass][Coverage][EntityView]")
{
	REQUIRE(EntityManager);

	// IntsArchetype carries no tags.
	const FMassEntityHandle Entity = EntityManager->CreateEntity(IntsArchetype);
	const FMassEntityView View(*EntityManager, Entity);

	INFO("HasTag<FTestTag_A>() is false on a tag-free archetype");
	CHECK_FALSE(View.HasTag<FTestTag_A>());
	INFO("HasTag<FTestTag_B>() is false on a tag-free archetype");
	CHECK_FALSE(View.HasTag<FTestTag_B>());

	EntityManager->DestroyEntity(Entity);
}

TEST_CASE_METHOD(FMassLLTEntityFixture, "Mass.Coverage.EntityView.OperatorEqualsOnSameEntity", "[Mass][Coverage][EntityView]")
{
	REQUIRE(EntityManager);

	const FMassEntityHandle Entity = EntityManager->CreateEntity(IntsArchetype);
	const FMassEntityView A(*EntityManager, Entity);
	const FMassEntityView B(*EntityManager, Entity);
	const FMassEntityView Default;

	INFO("Two views of the same entity compare equal");
	CHECK(A == B);
	INFO("Default views compare equal");
	CHECK(Default == FMassEntityView());

	EntityManager->DestroyEntity(Entity);
}

TEST_CASE_METHOD(FMassLLTEntityFixture, "Mass.Coverage.EntityView.OperatorEqualsOnDifferentEntities", "[Mass][Coverage][EntityView]")
{
	REQUIRE(EntityManager);

	const FMassEntityHandle E1 = EntityManager->CreateEntity(IntsArchetype);
	const FMassEntityHandle E2 = EntityManager->CreateEntity(IntsArchetype);
	const FMassEntityView V1(*EntityManager, E1);
	const FMassEntityView V2(*EntityManager, E2);

	INFO("Views of distinct entities are not equal");
	CHECK_FALSE(V1 == V2);

	EntityManager->DestroyEntity(E1);
	EntityManager->DestroyEntity(E2);
}

} // namespace UE::Mass::LLT

UE_ENABLE_OPTIMIZATION_SHIP
