// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "CoreMinimal.h"
#include "TestHarness.h"

#include "UAFAnimNodeDescContainerTestTypes.h"
#include "StructUtils/InstancedStruct.h"
#include "UAF/AnimNodeCore/UAFAnimNodeDescContainer.h"
#include "UAF/AnimNodeCore/UAFAnimNodeReferenceCollector.h"
#include "UAF/AnimNodeCore/UAFAnimNodeUpdate.h"
#include "UAF/AnimNodeCore/UAFModifierAnimNode.h"
#include "UAF/AnimOps/UAFNullAnimOp.h"

#include <catch2/catch_test_macros.hpp>

namespace UE::UAF::AnimNodeDescContainerTests
{
	// Keeps a reference to its desc, as most nodes do, and records whether the desc is alive when it dies
	class FDescContainerTestNode : public FUAFModifierAnimNode
	{
	public:
		// For TUAFAnimNodeDescContainer.
		using DescType = FUAFDescContainerTestDesc;

		FDescContainerTestNode(FUAFAnimGraphUpdateContext& Context, const FUAFDescContainerTestDesc& InDesc)
			: FUAFModifierAnimNode(Context)
			, Desc(InDesc)
		{
			InitializeAs<FDescContainerTestNode>(Context);
			InitializeModifier(Context, InDesc);
			++NumConstructed;
		}

		virtual ~FDescContainerTestNode() override
		{
			bWasDescAliveAtDestruction = FUAFDescContainerTestDesc::GetLiveDescs().Contains(&Desc);
			++NumDestroyed;
		}

		static void ResetCounters()
		{
			NumConstructed = 0;
			NumDestroyed = 0;
			bWasDescAliveAtDestruction = false;
		}

		const FUAFDescContainerTestDesc& Desc;

		inline static int32 NumConstructed = 0;
		inline static int32 NumDestroyed = 0;
		inline static bool bWasDescAliveAtDestruction = false;
	};

	// Returns a desc for the test node, in a FInstancedStruct as a notify spawn request carries it
	FInstancedStruct MakeTestDesc(int32 Tag)
	{
		FInstancedStruct Desc;
		Desc.InitializeAs<FUAFDescContainerTestDesc>();
		Desc.GetMutable<FUAFDescContainerTestDesc>().Tag = Tag;
		return Desc;
	}
}

UE::UAF::FUAFAnimNodePtr FUAFDescContainerTestDesc::CreateInstance(UE::UAF::FUAFAnimGraphUpdateContext& Context) const
{
	return UE::UAF::MakeAnimNode<UE::UAF::AnimNodeDescContainerTests::FDescContainerTestNode>(Context, *this);
}

TEST_CASE("FUAFAnimNodeDescContainer.HoldsTheNodeMadeFromTheDesc", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;
	using namespace UE::UAF::AnimNodeDescContainerTests;

	FDescContainerTestNode::ResetCounters();
	FUAFAnimNodeReferenceCollector GCReferences;
	FUAFAnimGraphUpdateContext Context(nullptr, nullptr, GCReferences, 0.0f);

	FInstancedStruct Desc = MakeTestDesc(7);
	const FUAFDescContainerTestDesc* DescMemory = Desc.GetPtr<FUAFDescContainerTestDesc>();

	const FUAFAnimNodePtr Container = MakeAnimNode<FUAFAnimNodeDescContainer>(Context, MoveTemp(Desc));
	REQUIRE(Container.IsValid());
	REQUIRE(FDescContainerTestNode::NumConstructed == 1);

	// The container is a modifier, so it can take the place of the node in a chain of modifiers
	CHECK(Container->IsModifier());

	// The caller gave the desc away. The node reads the desc that the container owns, without a copy
	CHECK_FALSE(Desc.IsValid());
	const FUAFAnimNodePtr& Child = static_cast<const FUAFModifierAnimNode*>(Container.GetReference())->GetChild();
	REQUIRE(Child.IsValid());
	CHECK(Child->GetParent() == Container.GetReference());

	const FDescContainerTestNode* Node = static_cast<const FDescContainerTestNode*>(Child.GetReference());
	CHECK(&Node->Desc == DescMemory);
	CHECK(Node->Desc.Tag == 7);
}

TEST_CASE("FUAFAnimNodeDescContainer.KeepsTheDescUntilTheNodeIsDestroyed", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;
	using namespace UE::UAF::AnimNodeDescContainerTests;

	FDescContainerTestNode::ResetCounters();
	FUAFAnimNodeReferenceCollector GCReferences;
	const FUAFDescContainerTestDesc* DescMemory = nullptr;

	{
		FUAFAnimGraphUpdateContext Context(nullptr, nullptr, GCReferences, 0.0f);

		FInstancedStruct Desc = MakeTestDesc(3);
		DescMemory = Desc.GetPtr<FUAFDescContainerTestDesc>();

		FUAFAnimNodePtr Container = MakeAnimNode<FUAFAnimNodeDescContainer>(Context, MoveTemp(Desc));
		REQUIRE(FDescContainerTestNode::NumConstructed == 1);
		CHECK(FUAFDescContainerTestDesc::GetLiveDescs().Contains(DescMemory));

		// The update context destroys the container and its child when it ends
		Container = nullptr;
		CHECK(FDescContainerTestNode::NumDestroyed == 0);
	}

	// The context destroyed the node before the container, so the desc was still alive
	CHECK(FDescContainerTestNode::NumDestroyed == 1);
	CHECK(FDescContainerTestNode::bWasDescAliveAtDestruction);
	CHECK_FALSE(FUAFDescContainerTestDesc::GetLiveDescs().Contains(DescMemory));
}

TEST_CASE("FUAFAnimNodeDescContainer.MakeNodeCallbackReceivesTheContextAndItsOwnDesc", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;
	using namespace UE::UAF::AnimNodeDescContainerTests;

	FDescContainerTestNode::ResetCounters();
	FUAFAnimNodeReferenceCollector GCReferences;
	const FUAFDescContainerTestDesc* DescMemory = nullptr;

	{
		FUAFAnimGraphUpdateContext Context(nullptr, nullptr, GCReferences, 0.0f);

		FInstancedStruct Desc = MakeTestDesc(9);
		DescMemory = Desc.GetPtr<FUAFDescContainerTestDesc>();

		// A caller that makes the node itself, as the notify injection site does to hand the node its child.
		const FInstancedStruct* DescSeenByCaller = nullptr;
		const FUAFAnimGraphUpdateContext* ContextSeenByCaller = nullptr;
		FUAFAnimNodePtr Container = MakeAnimNode<FUAFAnimNodeDescContainer>(Context, MoveTemp(Desc),
			[&DescSeenByCaller, &ContextSeenByCaller](FUAFAnimGraphUpdateContext& UpdateContext, const FInstancedStruct& OwnedDesc)
			{
				DescSeenByCaller = &OwnedDesc;
				ContextSeenByCaller = &UpdateContext;
				return MakeAnimNode<FDescContainerTestNode>(UpdateContext, OwnedDesc.Get<FUAFDescContainerTestDesc>());
			});
		REQUIRE(FDescContainerTestNode::NumConstructed == 1);

		// The caller received the context of the container and the desc that the container owns, and the node reads
		// that desc without a copy.
		CHECK(ContextSeenByCaller == &Context);
		REQUIRE(DescSeenByCaller != nullptr);
		CHECK(DescSeenByCaller->GetPtr<FUAFDescContainerTestDesc>() == DescMemory);
		const FUAFAnimNodePtr& Child = static_cast<const FUAFModifierAnimNode*>(Container.GetReference())->GetChild();
		REQUIRE(Child.IsValid());
		const FDescContainerTestNode* Node = static_cast<const FDescContainerTestNode*>(Child.GetReference());
		CHECK(&Node->Desc == DescMemory);
		CHECK(Node->Desc.Tag == 9);

		Container = nullptr;
	}

	// The node was destroyed before the container, so its desc was still alive.
	CHECK(FDescContainerTestNode::NumDestroyed == 1);
	CHECK(FDescContainerTestNode::bWasDescAliveAtDestruction);
	CHECK_FALSE(FUAFDescContainerTestDesc::GetLiveDescs().Contains(DescMemory));
}

TEST_CASE("FUAFAnimNodeDescContainer.NullNodeFromMakeNodeCallbackLeavesTheNullPose", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;
	using namespace UE::UAF::AnimNodeDescContainerTests;

	FUAFAnimNodeReferenceCollector GCReferences;
	FUAFAnimGraphUpdateContext Context(nullptr, nullptr, GCReferences, 0.0f);

	FUAFAnimNodePtr Container = MakeAnimNode<FUAFAnimNodeDescContainer>(Context, MakeTestDesc(1),
		[](FUAFAnimGraphUpdateContext& UpdateContext, const FInstancedStruct& OwnedDesc)
		{
			return FUAFAnimNodePtr();
		});

	// The container still holds a pose for its parent, as any modifier without a child does.
	const FUAFAnimNodePtr& Child = static_cast<const FUAFModifierAnimNode*>(Container.GetReference())->GetChild();
	REQUIRE(Child.IsValid());
	CHECK(Child->GetPostAnimOp() == FUAFNullAnimOp::Get());

	Container = nullptr;
}

TEST_CASE("TUAFAnimNodeDescContainer.KeepsTheDescThroughTheNodeDestructor", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;
	using namespace UE::UAF::AnimNodeDescContainerTests;

	FDescContainerTestNode::ResetCounters();
	FUAFAnimNodeReferenceCollector GCReferences;

	{
		FUAFAnimGraphUpdateContext Context(nullptr, nullptr, GCReferences, 0.0f);

		FUAFDescContainerTestDesc Desc;
		Desc.Tag = 5;

		FUAFAnimNodePtr Node = MakeAnimNodeWithDesc<FDescContainerTestNode>(Context, Desc);
		REQUIRE(FDescContainerTestNode::NumConstructed == 1);

		// The node reads the copy that it owns, not the desc of the caller.
		const FDescContainerTestNode* TypedNode = static_cast<const FDescContainerTestNode*>(Node.GetReference());
		CHECK(&TypedNode->Desc != &Desc);
		CHECK(TypedNode->Desc.Tag == 5);

		Node = nullptr;
	}

	// The wrapped node is a base of the container, so its destructor runs after the container's own.
	// The desc must still be alive then.
	CHECK(FDescContainerTestNode::NumDestroyed == 1);
	CHECK(FDescContainerTestNode::bWasDescAliveAtDestruction);
	CHECK(FUAFDescContainerTestDesc::GetLiveDescs().IsEmpty());
}
