// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "CoreMinimal.h"
#include "TestHarness.h"

#include "Components/SkeletalMeshComponent.h"
#include "ControlRig.h"
#include "ControlRigAssetReference.h"
#include "Graph/UAFSystemOutputComponent.h"
#include "UAFAssetInstance.h"
#include "UAFControlRigTestUtils.h"
#include "UAF/AnimNodeCore/UAFAnimNodeReferenceCollector.h"
#include "UAF/AnimNodeCore/UAFAnimNodeUpdate.h"
#include "UAF/AnimNodes/UAFControlRigModifierNode.h"
#include "UAF/AnimNodes/UAFControlRigNode.h"
#include "UAF/AnimOpCore/UAFAnimOpListBase.h"
#include "UAF/AnimOps/UAFBlendTwoAnimOp.h"
#include "UAF/AnimOps/UAFControlRigAnimOp.h"
#include "UAF/AnimOps/UAFDuplicatePoseAnimOp.h"
#include "UObject/Package.h"
#include "UObject/StrongObjectPtr.h"
#include "UObject/UnrealType.h"

#include <catch2/catch_test_macros.hpp>

namespace UE::UAF::ControlRigModifierTests
{
	// Returns the AnimOps held by a list AnimOp, or an empty array when the AnimOp is not a list
	static TArray<const FUAFAnimOp*> GetChainAnimOps(const FUAFAnimOp* AnimOp)
	{
		TArray<const FUAFAnimOp*> Result;

		if (AnimOp != nullptr && AnimOp->GetStruct() == FUAFAnimOpListBase::StaticStruct())
		{
			static_cast<const FUAFAnimOpListBase*>(AnimOp)->GetAnimOps(Result);
		}

		return Result;
	}

	/**
	 * Owns a Control Rig modifier node and everything it needs to build a rig.
	 *
	 * Anim nodes must be created and destroyed inside a live update context, so every step opens its own
	 * scope. The node takes no child, which leaves the overlay holding the null pose node that an
	 * unconnected pose pin gives it.
	 */
	struct FTestGraph
	{
		TStrongObjectPtr<UPackage> HostObject;
		TStrongObjectPtr<USkeletalMeshComponent> MeshComponent;
		FUAFAssetInstance Instance;
		FUAFAnimNodeReferenceCollector GCReferences;
		FUAFControlRigModifierDesc Desc;
		FUAFAnimNodePtr Root;

		FTestGraph()
			: HostObject(CreatePackage(TEXT("/Temp/UAFControlRigModifierNodeTests")))
			, MeshComponent(NewObject<USkeletalMeshComponent>(GetTransientPackage(), USkeletalMeshComponent::StaticClass(), NAME_None, RF_Transient))
		{
			Tests::FUAFControlRigNodeTests::SetSkeletalMeshComponent(Instance.GetOrAddComponent<FUAFSystemOutputComponent>(), MeshComponent.Get());

			// Keep the fade deterministic rather than rely on the engine wide default
			Desc.BlendSettings.BlendOption = EAlphaBlendOption::Linear;
			Desc.SetControlRigReference(FControlRigAssetStrongReference(TSubclassOf<UControlRig>(UControlRig::StaticClass())));
		}

		~FTestGraph()
		{
			// Guards against a test that returns early: releasing the last reference outside a live
			// update context asserts
			if (Root.IsValid())
			{
				Destroy();
			}
		}

		void Build()
		{
			FUAFAnimGraphUpdateContext Context(HostObject.Get(), &Instance, GCReferences, 0.0f);
			Root = Desc.CreateInstance(Context);
		}

		// Runs one update pass and returns the AnimOps the graph queued
		TArray<FUAFAnimOp*> Update()
		{
			FUAFAnimGraphUpdateContext Context(HostObject.Get(), &Instance, GCReferences, 0.0f);
			return UpdateGraph(Context, *Root);
		}

		void Destroy()
		{
			FUAFAnimGraphUpdateContext Context(HostObject.Get(), &Instance, GCReferences, 0.0f);
			Root = nullptr;
		}
	};
}

/**
 * A control rig commonly carries state between updates, in a simulation or a spring node. The overlay
 * base defaults to skipping its AnimOp at zero weight, which would let that state go stale and pop when
 * the weight comes back, so this descriptor overrides the default.
 */
TEST_CASE("FUAFControlRigModifierDesc.DefaultsToEvaluateAndDiscard", "[UAF][UAFControlRig][unit][MustPass]")
{
	using namespace UE::UAF;

	const FUAFControlRigModifierDesc Desc;
	CHECK_EQUAL(Desc.DisabledMode, EUAFOverlayDisabledMode::EvaluateAndDiscard);
}

/**
 * The two Control Rig descriptors derive from different anim node bases, so each declares the rig members itself.
 * FUAFControlRigDesc::Upgrade copies those members by name, and the factory swaps one descriptor for the other when
 * the kind of the rig changes. A member that only one of them declares would be lost on either path.
 */
TEST_CASE("UAFControlRigDescs.DeclareTheSameRigProperties", "[UAF][UAFControlRig][unit][MustPass]")
{
	using namespace UE::UAF;

	// Own members only, without the anim node bases, and without the members kept to convert old content
	auto GetOwnProperties = [](const UScriptStruct* Struct)
	{
		TMap<FName, const FProperty*> Result;
		for (TFieldIterator<FProperty> PropertyIt(Struct, EFieldIterationFlags::None); PropertyIt; ++PropertyIt)
		{
			if (!PropertyIt->HasAnyPropertyFlags(CPF_Deprecated))
			{
				Result.Add(PropertyIt->GetFName(), *PropertyIt);
			}
		}
		return Result;
	};

	const TMap<FName, const FProperty*> Generator = GetOwnProperties(FUAFControlRigDesc::StaticStruct());
	const TMap<FName, const FProperty*> Modifier = GetOwnProperties(FUAFControlRigModifierDesc::StaticStruct());

	REQUIRE_FALSE(Generator.IsEmpty());
	CHECK_EQUAL(Generator.Num(), Modifier.Num());
	for (const TPair<FName, const FProperty*>& Pair : Generator)
	{
		const FProperty* const* ModifierProperty = Modifier.Find(Pair.Key);
		REQUIRE_MESSAGE(TCHAR_TO_UTF8(*Pair.Key.ToString()), ModifierProperty != nullptr);
		CHECK_MESSAGE(TCHAR_TO_UTF8(*Pair.Key.ToString()), (*ModifierProperty)->SameType(Pair.Value));
	}
}

TEST_CASE("FUAFControlRigModifier.WrapsTheRigInABlendAtAPartialWeight", "[UAF][UAFControlRig][unit][MustPass]")
{
	using namespace UE::UAF;
	using namespace UE::UAF::ControlRigModifierTests;

	FTestGraph Graph;
	Graph.Desc.Alpha.SetConstantValue(0.5f);
	Graph.Build();

	const TArray<FUAFAnimOp*> AnimOps = Graph.Update();
	REQUIRE_FALSE(AnimOps.IsEmpty());

	// The overlay brackets the rig with a copy of the input pose and a blend back towards it
	const TArray<const FUAFAnimOp*> Chain = GetChainAnimOps(AnimOps.Last());
	REQUIRE(Chain.Num() == 3);
	CHECK_EQUAL(Chain[0]->GetStruct(), FUAFDuplicatePoseAnimOp::StaticStruct());
	CHECK_EQUAL(Chain[1]->GetStruct(), FUAFControlRigAnimOp::StaticStruct());
	CHECK_EQUAL(Chain[2]->GetStruct(), FUAFBlendTwoAnimOp::StaticStruct());

	Graph.Destroy();
}

TEST_CASE("FUAFControlRigModifier.RunsTheRigAloneAtFullWeight", "[UAF][UAFControlRig][unit][MustPass]")
{
	using namespace UE::UAF;
	using namespace UE::UAF::ControlRigModifierTests;

	// At full weight the rig's pose is the output, so a copy and a blend would cancel out
	FTestGraph Graph;
	Graph.Desc.Alpha.SetConstantValue(1.0f);
	Graph.Build();

	const TArray<FUAFAnimOp*> AnimOps = Graph.Update();
	REQUIRE_FALSE(AnimOps.IsEmpty());

	CHECK_EQUAL(AnimOps.Last()->GetStruct(), FUAFControlRigAnimOp::StaticStruct());

	Graph.Destroy();
}

TEST_CASE("FUAFControlRigModifier.StillRunsTheRigAtZeroWeight", "[UAF][UAFControlRig][unit][MustPass]")
{
	using namespace UE::UAF;
	using namespace UE::UAF::ControlRigModifierTests;

	// EvaluateAndDiscard keeps the whole chain installed at zero weight. The blend then returns the
	// untouched input pose, and the rig has still advanced its own state
	FTestGraph Graph;
	Graph.Desc.Alpha.SetConstantValue(0.0f);
	Graph.Build();

	const TArray<FUAFAnimOp*> AnimOps = Graph.Update();
	REQUIRE_FALSE(AnimOps.IsEmpty());

	const TArray<const FUAFAnimOp*> Chain = GetChainAnimOps(AnimOps.Last());
	REQUIRE(Chain.Num() == 3);
	CHECK_EQUAL(Chain[1]->GetStruct(), FUAFControlRigAnimOp::StaticStruct());

	Graph.Destroy();
}
