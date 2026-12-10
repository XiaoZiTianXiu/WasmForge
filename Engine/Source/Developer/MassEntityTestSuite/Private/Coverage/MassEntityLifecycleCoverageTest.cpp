// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AITestsCommon.h"
#include "MassEntityManager.h"
#include "MassEntityTestTypes.h"
#include "MassEntityView.h"

#define LOCTEXT_NAMESPACE "MassTest"

UE_DISABLE_OPTIMIZATION_SHIP

namespace UE::Mass::Test::Coverage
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
//                      them on dead handles. Source of truth: the assert is in
//                      MassEntityManager.cpp:2435 (Reserved) and MassEntityManager.cpp:2428
//                      (Built). The doxygen at MassEntityManager.h:740 mentions
//                      "expecting a valid EntityHandle" for IsEntityBuilt only -
//                      the matching doc on IsEntityReserved is currently absent.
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

struct FLifecycle_DefaultHandleStates : FEntityTestBase
{
	virtual bool InstantTest() override
	{
		CA_ASSUME(EntityManager);

		const FMassEntityHandle Default;
		AITEST_FALSE("Default handle is not valid",  EntityManager->IsEntityValid(Default));
		AITEST_FALSE("Default handle is not active", EntityManager->IsEntityActive(Default));
		// Note: IsEntityReserved/IsEntityBuilt are NOT safe to call on a default
		// handle - they assert via CheckIfEntityIsValid(). See header comment.
		return true;
	}
};
IMPLEMENT_AI_INSTANT_TEST(FLifecycle_DefaultHandleStates, "System.Mass.Coverage.Lifecycle.DefaultHandleStates");

struct FLifecycle_ReservedNotBuilt : FEntityTestBase
{
	virtual bool InstantTest() override
	{
		CA_ASSUME(EntityManager);

		const FMassEntityHandle Reserved = EntityManager->ReserveEntity();
		AITEST_TRUE ("Reserved handle is valid",      EntityManager->IsEntityValid(Reserved));
		AITEST_FALSE("Reserved handle is not active", EntityManager->IsEntityActive(Reserved));
		AITEST_TRUE ("Reserved handle is reserved",   EntityManager->IsEntityReserved(Reserved));

		// Cleanup so TearDown doesn't see leaks.
		EntityManager->ReleaseReservedEntity(Reserved);
		return true;
	}
};
IMPLEMENT_AI_INSTANT_TEST(FLifecycle_ReservedNotBuilt, "System.Mass.Coverage.Lifecycle.ReservedNotBuilt");

struct FLifecycle_BuiltViaCreateEntity : FEntityTestBase
{
	virtual bool InstantTest() override
	{
		CA_ASSUME(EntityManager);

		const FMassEntityHandle Entity = EntityManager->CreateEntity(IntsArchetype);
		AITEST_TRUE ("Built handle is valid",        EntityManager->IsEntityValid(Entity));
		AITEST_TRUE ("Built handle is active",       EntityManager->IsEntityActive(Entity));
		AITEST_FALSE("Built handle is not reserved", EntityManager->IsEntityReserved(Entity));

		EntityManager->DestroyEntity(Entity);
		return true;
	}
};
IMPLEMENT_AI_INSTANT_TEST(FLifecycle_BuiltViaCreateEntity, "System.Mass.Coverage.Lifecycle.BuiltViaCreateEntity");

struct FLifecycle_BuiltViaReserveAndBuild : FEntityTestBase
{
	virtual bool InstantTest() override
	{
		CA_ASSUME(EntityManager);

		const FMassEntityHandle Entity = EntityManager->ReserveEntity();
		EntityManager->BuildEntity(Entity, IntsArchetype);
		AITEST_TRUE ("Reserved+Built handle is valid",        EntityManager->IsEntityValid(Entity));
		AITEST_TRUE ("Reserved+Built handle is active",       EntityManager->IsEntityActive(Entity));
		AITEST_FALSE("Reserved+Built handle is not reserved", EntityManager->IsEntityReserved(Entity));

		EntityManager->DestroyEntity(Entity);
		return true;
	}
};
IMPLEMENT_AI_INSTANT_TEST(FLifecycle_BuiltViaReserveAndBuild, "System.Mass.Coverage.Lifecycle.BuiltViaReserveAndBuild");

struct FLifecycle_DestroyInvalidatesHandle : FEntityTestBase
{
	virtual bool InstantTest() override
	{
		CA_ASSUME(EntityManager);

		const FMassEntityHandle Entity = EntityManager->CreateEntity(IntsArchetype);
		AITEST_TRUE("Pre-destroy: handle is valid", EntityManager->IsEntityValid(Entity));

		EntityManager->DestroyEntity(Entity);

		AITEST_FALSE("Post-destroy: handle is not valid", EntityManager->IsEntityValid(Entity));
		// IsEntityActive/IsEntityReserved/IsEntityBuilt all become unsafe once
		// the handle goes invalid (the latter two assert; the former is safe
		// by impl today but the contract guarantees nothing for stale handles,
		// so we don't lean on it).
		return true;
	}
};
IMPLEMENT_AI_INSTANT_TEST(FLifecycle_DestroyInvalidatesHandle, "System.Mass.Coverage.Lifecycle.DestroyInvalidatesHandle");

struct FLifecycle_ReleaseReservedInvalidatesHandle : FEntityTestBase
{
	virtual bool InstantTest() override
	{
		CA_ASSUME(EntityManager);

		const FMassEntityHandle Reserved = EntityManager->ReserveEntity();
		AITEST_TRUE("Pre-release: handle is valid", EntityManager->IsEntityValid(Reserved));

		EntityManager->ReleaseReservedEntity(Reserved);

		AITEST_FALSE("Post-release: handle is not valid", EntityManager->IsEntityValid(Reserved));
		// IsEntityReserved is unsafe once the handle has been released - see header.
		return true;
	}
};
IMPLEMENT_AI_INSTANT_TEST(FLifecycle_ReleaseReservedInvalidatesHandle, "System.Mass.Coverage.Lifecycle.ReleaseReservedInvalidatesHandle");

struct FLifecycle_InvalidHandleSafePredicates : FEntityTestBase
{
	virtual bool InstantTest() override
	{
		CA_ASSUME(EntityManager);

		// Pin the documented contract:
		//   IsEntityValid  - always safe.
		//   IsEntityActive - always safe (returns false for invalid sentinel index).
		// We deliberately do NOT call IsEntityReserved or IsEntityBuilt here -
		// those assert via CheckIfEntityIsValid. Anyone "tightening" them to
		// add fast-path checks for invalid handles would silently change call-site
		// semantics. The assertion-on-invalid contract is documented for
		// IsEntityBuilt at MassEntityManager.h:740 ("expecting a valid
		// EntityHandle") and is enforced for IsEntityReserved by
		// MassEntityManager.cpp:2435.

		const FMassEntityHandle Default;
		AITEST_FALSE("Default: valid",  EntityManager->IsEntityValid(Default));
		AITEST_FALSE("Default: active", EntityManager->IsEntityActive(Default));

		// SerialNumber-mismatch path: real Index but wrong serial. This
		// exercises the SN gate inside IsEntityValid, not just the
		// out-of-range Index gate.
		const FMassEntityHandle Live = EntityManager->CreateEntity(IntsArchetype);
		const FMassEntityHandle ForgedSN(Live.Index, Live.SerialNumber + 1);
		AITEST_FALSE("Live Index, wrong SerialNumber: valid",  EntityManager->IsEntityValid(ForgedSN));
		AITEST_FALSE("Live Index, wrong SerialNumber: active", EntityManager->IsEntityActive(ForgedSN));

		// Out-of-range probes: an Index well beyond anything the manager
		// has allocated. Both gates should still report false safely.
		const FMassEntityHandle FarOutOfRange(0x7FFF'FFFE, 0xDEAD);
		AITEST_FALSE("Out-of-range Index: valid",  EntityManager->IsEntityValid(FarOutOfRange));
		AITEST_FALSE("Out-of-range Index: active", EntityManager->IsEntityActive(FarOutOfRange));

		EntityManager->DestroyEntity(Live);
		return true;
	}
};
IMPLEMENT_AI_INSTANT_TEST(FLifecycle_InvalidHandleSafePredicates, "System.Mass.Coverage.Lifecycle.InvalidHandleSafePredicates");

// Recycling: destroy + recreate must NOT make stale handles look valid

struct FLifecycle_RecyclingDoesNotRevalidateStaleHandle : FEntityTestBase
{
	virtual bool InstantTest() override
	{
		CA_ASSUME(EntityManager);

		// Snapshot handle, destroy entity, then create a batch of new
		// entities - at least one will land on the recycled slot if
		// recycling kicks in. If SerialNumber bumping is broken, the
		// snapshot handle would suddenly start validating again.
		const FMassEntityHandle Original = EntityManager->CreateEntity(IntsArchetype);
		const int32 OriginalIndex = Original.Index;
		const int32 OriginalSerial = Original.SerialNumber;

		EntityManager->DestroyEntity(Original);
		AITEST_FALSE("Snapshot is invalid right after destroy", EntityManager->IsEntityValid(Original));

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
				AITEST_NOT_EQUAL(
					"Recycled slot has bumped SerialNumber"
					, Replacement.SerialNumber
					, OriginalSerial);
				AITEST_TRUE("Replacement validates", EntityManager->IsEntityValid(Replacement));
			}
		}
		AITEST_TRUE("Recycling fired (free-list is LIFO)", bSlotWasRecycled);
		AITEST_FALSE("Snapshot stays invalid after recreation", EntityManager->IsEntityValid(Original));

		EntityManager->BatchDestroyEntities(Replacements);
		return true;
	}
};
IMPLEMENT_AI_INSTANT_TEST(FLifecycle_RecyclingDoesNotRevalidateStaleHandle, "System.Mass.Coverage.Lifecycle.RecyclingDoesNotRevalidateStaleHandle");

// FMassEntityView edge cases

struct FEntityView_DefaultConstructedIsUnset : FEntityTestBase
{
	virtual bool InstantTest() override
	{
		const FMassEntityView View;
		AITEST_FALSE("Default-constructed view is not set",   View.IsSet());
		AITEST_FALSE("Default-constructed view is not valid", View.IsValid());
		AITEST_EQUAL(
			"Default-constructed view's GetEntity is default handle"
			, View.GetEntity()
			, FMassEntityHandle());
		return true;
	}
};
IMPLEMENT_AI_INSTANT_TEST(FEntityView_DefaultConstructedIsUnset, "System.Mass.Coverage.EntityView.DefaultConstructedIsUnset");

struct FEntityView_TryMakeViewOnDefaultHandle : FEntityTestBase
{
	virtual bool InstantTest() override
	{
		CA_ASSUME(EntityManager);

		const FMassEntityHandle Default;
		const FMassEntityView View = FMassEntityView::TryMakeView(*EntityManager, Default);
		AITEST_FALSE("View of default handle is unset", View.IsSet());
		return true;
	}
};
IMPLEMENT_AI_INSTANT_TEST(FEntityView_TryMakeViewOnDefaultHandle, "System.Mass.Coverage.EntityView.TryMakeViewOnDefaultHandle");

struct FEntityView_TryMakeViewOnDestroyedEntity : FEntityTestBase
{
	virtual bool InstantTest() override
	{
		CA_ASSUME(EntityManager);

		const FMassEntityHandle Entity = EntityManager->CreateEntity(IntsArchetype);
		EntityManager->DestroyEntity(Entity);

		const FMassEntityView View = FMassEntityView::TryMakeView(*EntityManager, Entity);
		AITEST_FALSE("View of destroyed entity is unset", View.IsSet());
		return true;
	}
};
IMPLEMENT_AI_INSTANT_TEST(FEntityView_TryMakeViewOnDestroyedEntity, "System.Mass.Coverage.EntityView.TryMakeViewOnDestroyedEntity");

struct FEntityView_TryMakeViewOnValidEntity : FEntityTestBase
{
	virtual bool InstantTest() override
	{
		CA_ASSUME(EntityManager);

		const FMassEntityHandle Entity = EntityManager->CreateEntity(IntsArchetype);

		const FMassEntityView View = FMassEntityView::TryMakeView(*EntityManager, Entity);
		AITEST_TRUE ("View of built entity is set",                View.IsSet());
		AITEST_EQUAL("View round-trips the handle via GetEntity",  View.GetEntity(), Entity);

		EntityManager->DestroyEntity(Entity);
		return true;
	}
};
IMPLEMENT_AI_INSTANT_TEST(FEntityView_TryMakeViewOnValidEntity, "System.Mass.Coverage.EntityView.TryMakeViewOnValidEntity");

struct FEntityView_HasFragmentNegativesAndPositives : FEntityTestBase
{
	virtual bool InstantTest() override
	{
		CA_ASSUME(EntityManager);

		// IntsArchetype has FTestFragment_Int but NOT FTestFragment_Float.
		const FMassEntityHandle Entity = EntityManager->CreateEntity(IntsArchetype);
		const FMassEntityView View(*EntityManager, Entity);

		AITEST_TRUE ("HasFragment(in-archetype)     is true",  View.HasFragment<FTestFragment_Int>());
		AITEST_FALSE("HasFragment(not-in-archetype) is false", View.HasFragment<FTestFragment_Float>());

		// GetFragmentDataPtr returns nullptr for fragments not in the archetype
		// (rather than asserting - that's what GetFragmentData does).
		FTestFragment_Int*   PresentPtr = View.GetFragmentDataPtr<FTestFragment_Int>();
		FTestFragment_Float* AbsentPtr  = View.GetFragmentDataPtr<FTestFragment_Float>();
		AITEST_NOT_NULL("GetFragmentDataPtr returns non-null when fragment is present", PresentPtr);
		AITEST_NULL    ("GetFragmentDataPtr returns nullptr when fragment is absent",   AbsentPtr);

		EntityManager->DestroyEntity(Entity);
		return true;
	}
};
IMPLEMENT_AI_INSTANT_TEST(FEntityView_HasFragmentNegativesAndPositives, "System.Mass.Coverage.EntityView.HasFragmentNegativesAndPositives");

struct FEntityView_HasTagNegative : FEntityTestBase
{
	virtual bool InstantTest() override
	{
		CA_ASSUME(EntityManager);

		// IntsArchetype carries no tags.
		const FMassEntityHandle Entity = EntityManager->CreateEntity(IntsArchetype);
		const FMassEntityView View(*EntityManager, Entity);

		AITEST_FALSE("HasTag<FTestTag_A>() is false on a tag-free archetype", View.HasTag<FTestTag_A>());
		AITEST_FALSE("HasTag<FTestTag_B>() is false on a tag-free archetype", View.HasTag<FTestTag_B>());

		EntityManager->DestroyEntity(Entity);
		return true;
	}
};
IMPLEMENT_AI_INSTANT_TEST(FEntityView_HasTagNegative, "System.Mass.Coverage.EntityView.HasTagNegative");

struct FEntityView_OperatorEqualsOnSameEntity : FEntityTestBase
{
	virtual bool InstantTest() override
	{
		CA_ASSUME(EntityManager);

		const FMassEntityHandle Entity = EntityManager->CreateEntity(IntsArchetype);
		const FMassEntityView A(*EntityManager, Entity);
		const FMassEntityView B(*EntityManager, Entity);
		const FMassEntityView Default;

		AITEST_TRUE ("Two views of the same entity compare equal", A == B);
		AITEST_TRUE ("Default views compare equal",                Default == FMassEntityView());

		EntityManager->DestroyEntity(Entity);
		return true;
	}
};
IMPLEMENT_AI_INSTANT_TEST(FEntityView_OperatorEqualsOnSameEntity, "System.Mass.Coverage.EntityView.OperatorEqualsOnSameEntity");

struct FEntityView_OperatorEqualsOnDifferentEntities : FEntityTestBase
{
	virtual bool InstantTest() override
	{
		CA_ASSUME(EntityManager);

		const FMassEntityHandle E1 = EntityManager->CreateEntity(IntsArchetype);
		const FMassEntityHandle E2 = EntityManager->CreateEntity(IntsArchetype);
		const FMassEntityView V1(*EntityManager, E1);
		const FMassEntityView V2(*EntityManager, E2);

		AITEST_FALSE("Views of distinct entities are not equal", V1 == V2);

		EntityManager->DestroyEntity(E1);
		EntityManager->DestroyEntity(E2);
		return true;
	}
};
IMPLEMENT_AI_INSTANT_TEST(FEntityView_OperatorEqualsOnDifferentEntities, "System.Mass.Coverage.EntityView.OperatorEqualsOnDifferentEntities");

} // namespace UE::Mass::Test::Coverage

UE_ENABLE_OPTIMIZATION_SHIP

#undef LOCTEXT_NAMESPACE

