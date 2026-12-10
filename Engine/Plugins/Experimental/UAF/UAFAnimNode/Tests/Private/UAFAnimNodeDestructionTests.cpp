// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "CoreMinimal.h"
#include "TestHarness.h"

#include "UAFAnimNodeTests.h"
#include "UAF/AnimNodeCore/UAFAnimNode.h"
#include "UAF/AnimNodeCore/UAFAnimNodeReferenceCollector.h"
#include "UAF/AnimNodeCore/UAFAnimNodeUpdate.h"
#include "UAF/AnimNodeCore/IUAFTransitionNode.h"
#include "UAF/AnimNodes/UAFBlendSpacePlayerNode.h"
#include "UAF/AnimNodes/UAFSimpleTransitionNode.h"
#include "Misc/ScopeExit.h"

#include <catch2/catch_test_macros.hpp>

// ---------------------------------------------------------------------------
// Test fixtures
//
// Nodes destroy in two passes: BeginDestroy detaches the children of a node, which
// queues them above it, and the node is freed only once they are gone. These nodes
// record their destruction in a shared log so a test can check that a parent outlives
// its children, and that a child is detached when it dies.
// ---------------------------------------------------------------------------

namespace UE::UAF::AnimNodeDestructionTests
{
	// The destruction events in the order they happened
	static TArray<FString> GDestructionLog;

	class FDestructionTestNode : public FUAFAnimNode
	{
	public:
		explicit FDestructionTestNode(FUAFAnimGraphUpdateContext& Context, const TCHAR* InName = TEXT("Unnamed"))
			: FUAFAnimNode(Context)
			, Name(InName)
		{
			InitializeAs<FDestructionTestNode>(Context);

			// Leaf nodes must have a PostAnimOp; setting one is harmless for non-leaves.
			SetPostAnimOp(&PostOp);
		}

		virtual ~FDestructionTestNode() override
		{
			// A node that still has a parent when it dies outlived the detach, its parent pointer may dangle
			GDestructionLog.Add(FString::Printf(TEXT("~%ls%ls"), *Name, GetParent() != nullptr ? TEXT("[Attached]") : TEXT("")));
		}

		int32 TestAddChild(const FUAFAnimNodePtr& Child)
		{
			const int32 ChildIndex = AddChild(Child);

			// Our PostOp consumes every child we have
			PostOp = Tests::FUAFDummyPostAnimOp(GetNumChildren());

			return ChildIndex;
		}

		FString Name;

	private:
		Tests::FUAFDummyPostAnimOp PostOp;
	};

	// Records when BeginDestroy is called
	class FBeginDestroyTestNode : public FDestructionTestNode
	{
	public:
		FBeginDestroyTestNode(FUAFAnimGraphUpdateContext& Context, const TCHAR* InName)
			: FDestructionTestNode(Context, InName)
		{
		}

	protected:
		virtual void BeginDestroy(FUAFAnimGraphUpdateContext& Context) override
		{
			GDestructionLog.Add(FString::Printf(TEXT("BeginDestroy:%ls"), *Name));
			FDestructionTestNode::BeginDestroy(Context);
		}
	};

	// Records the state of its children slots once the base BeginDestroy returns
	class FChildSlotsTestNode : public FDestructionTestNode
	{
	public:
		FChildSlotsTestNode(FUAFAnimGraphUpdateContext& Context, const TCHAR* InName)
			: FDestructionTestNode(Context, InName)
		{
		}

	protected:
		virtual void BeginDestroy(FUAFAnimGraphUpdateContext& Context) override
		{
			FDestructionTestNode::BeginDestroy(Context);

			int32 NumEmptySlots = 0;
			for (const FUAFAnimNodePtr& Child : GetChildren())
			{
				if (!Child)
				{
					NumEmptySlots++;
				}
			}

			GDestructionLog.Add(FString::Printf(TEXT("Slots:%d,Empty:%d"), GetNumChildren(), NumEmptySlots));
		}
	};

	// Holds a reference to its child outside of its list of children, as some nodes do to access it directly
	class FExtraReferenceTestNode : public FDestructionTestNode
	{
	public:
		FExtraReferenceTestNode(FUAFAnimGraphUpdateContext& Context, const TCHAR* InName, const FUAFAnimNodePtr& InChild)
			: FDestructionTestNode(Context, InName)
			, ExtraReference(InChild)
		{
			TestAddChild(InChild);
		}

	protected:
		virtual void BeginDestroy(FUAFAnimGraphUpdateContext& Context) override
		{
			FDestructionTestNode::BeginDestroy(Context);

			// Detaching our children doesn't release this reference, the child would otherwise outlive us
			ExtraReference = nullptr;
		}

	private:
		FUAFAnimNodePtr ExtraReference;
	};

	// A blend space player that holds logged nodes as its samples, so it needs no blend space asset
	// The player keeps every sample alive, an active sample is also one of its children and an inactive one is not
	class FBlendSpacePlayerTestNode : public FUAFBlendSpacePlayerNode
	{
	public:
		FBlendSpacePlayerTestNode(FUAFAnimGraphUpdateContext& Context, const FUAFBlendSpacePlayerNodeDesc& InDesc)
			: FUAFBlendSpacePlayerNode(Context, InDesc)
		{
			SampleStates.SetNum(2);
			SampleStates[0].RootNode = MakeAnimNode<FDestructionTestNode>(Context, TEXT("ActiveSample"));
			SampleStates[1].RootNode = MakeAnimNode<FDestructionTestNode>(Context, TEXT("InactiveSample"));

			AddChild(SampleStates[0].RootNode);
		}

		virtual ~FBlendSpacePlayerTestNode() override
		{
			GDestructionLog.Add(TEXT("~Player"));
		}
	};

	// Returns the position of the entry in the destruction log, INDEX_NONE if absent
	static int32 FindLogEntry(const TCHAR* Entry)
	{
		return GDestructionLog.IndexOfByKey(FString(Entry));
	}
}

// ---------------------------------------------------------------------------
// Destruction order
// ---------------------------------------------------------------------------

TEST_CASE("FUAFAnimNode.Destruction.ChildrenBeforeParent", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;
	using namespace UE::UAF::AnimNodeDestructionTests;

	UObject* HostObject = nullptr;
	FUAFAssetInstance* VariablesOwner = nullptr;
	FUAFAnimNodeReferenceCollector GCReferences;

	GDestructionLog.Reset();

	{
		FUAFAnimGraphUpdateContext Context(HostObject, VariablesOwner, GCReferences, 0.0f);

		// Root -> (ChildA -> Grandchild), ChildB
		FUAFAnimNodePtr Root = MakeAnimNode<FDestructionTestNode>(Context, TEXT("Root"));
		FUAFAnimNodePtr ChildA = MakeAnimNode<FDestructionTestNode>(Context, TEXT("ChildA"));
		FUAFAnimNodePtr ChildB = MakeAnimNode<FDestructionTestNode>(Context, TEXT("ChildB"));
		FUAFAnimNodePtr Grandchild = MakeAnimNode<FDestructionTestNode>(Context, TEXT("Grandchild"));

		static_cast<FDestructionTestNode*>(ChildA.GetReference())->TestAddChild(Grandchild);
		static_cast<FDestructionTestNode*>(Root.GetReference())->TestAddChild(ChildA);
		static_cast<FDestructionTestNode*>(Root.GetReference())->TestAddChild(ChildB);

		// Only the root keeps the hierarchy alive
		Grandchild = nullptr;
		ChildB = nullptr;
		ChildA = nullptr;
		Root = nullptr;

		// Nodes are destroyed when the context ends
		CHECK(GDestructionLog.IsEmpty());
	}

	REQUIRE(GDestructionLog.Num() == 4);

	// Every child is detached and destroyed while its parent is still alive
	const int32 RootIndex = FindLogEntry(TEXT("~Root"));
	const int32 ChildAIndex = FindLogEntry(TEXT("~ChildA"));
	const int32 ChildBIndex = FindLogEntry(TEXT("~ChildB"));
	const int32 GrandchildIndex = FindLogEntry(TEXT("~Grandchild"));

	REQUIRE(RootIndex != INDEX_NONE);
	REQUIRE(ChildAIndex != INDEX_NONE);
	REQUIRE(ChildBIndex != INDEX_NONE);
	REQUIRE(GrandchildIndex != INDEX_NONE);

	CHECK(GrandchildIndex < ChildAIndex);
	CHECK(ChildAIndex < RootIndex);
	CHECK(ChildBIndex < RootIndex);
}

TEST_CASE("FUAFAnimNode.Destruction.SurvivingChildIsDetached", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;
	using namespace UE::UAF::AnimNodeDestructionTests;

	UObject* HostObject = nullptr;
	FUAFAssetInstance* VariablesOwner = nullptr;
	FUAFAnimNodeReferenceCollector GCReferences;

	GDestructionLog.Reset();

	FUAFAnimNodePtr Child;

	// Releasing a node needs a live context, this also covers a failed REQUIRE unwinding the test
	ON_SCOPE_EXIT
	{
		FUAFAnimGraphUpdateContext Context(HostObject, VariablesOwner, GCReferences, 0.0f);
		Child = nullptr;
	};

	{
		FUAFAnimGraphUpdateContext Context(HostObject, VariablesOwner, GCReferences, 0.0f);

		FUAFAnimNodePtr Root = MakeAnimNode<FDestructionTestNode>(Context, TEXT("Root"));
		Child = MakeAnimNode<FDestructionTestNode>(Context, TEXT("Child"));

		static_cast<FDestructionTestNode*>(Root.GetReference())->TestAddChild(Child);
		REQUIRE(Child->GetParent() == Root.GetReference());

		Root = nullptr;
	}

	// The root is gone but the child we hold must not point at it anymore
	REQUIRE(GDestructionLog.Num() == 1);
	CHECK(GDestructionLog[0] == TEXT("~Root"));
	CHECK(Child->GetParent() == nullptr);

	// Graph destruction
	{
		FUAFAnimGraphUpdateContext Context(HostObject, VariablesOwner, GCReferences, 0.0f);
		Child = nullptr;
	}

	REQUIRE(GDestructionLog.Num() == 2);
	CHECK(GDestructionLog[1] == TEXT("~Child"));
}

TEST_CASE("FUAFAnimNode.Destruction.TransitionSourceBeforeOwner", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;
	using namespace UE::UAF::AnimNodeDestructionTests;

	UObject* HostObject = nullptr;
	FUAFAssetInstance* VariablesOwner = nullptr;
	FUAFAnimNodeReferenceCollector GCReferences;

	GDestructionLog.Reset();

	{
		FUAFAnimGraphUpdateContext Context(HostObject, VariablesOwner, GCReferences, 0.0f);

		// Root -> Transition -> [SourceModifier -> Source, Target], mid-blend
		FUAFAnimNodePtr Root = MakeAnimNode<FDestructionTestNode>(Context, TEXT("Root"));
		FUAFAnimNodePtr Source = MakeAnimNode<FDestructionTestNode>(Context, TEXT("Source"));
		FUAFAnimNodePtr Target = MakeAnimNode<FDestructionTestNode>(Context, TEXT("Target"));
		FUAFAnimNodePtr Transition = MakeAnimNode<FUAFSimpleTransitionNode>(
			Context, Source, Target, 1.0f, EAlphaBlendOption::Linear, EUAFTimedTransitionPhaseSync::None);

		static_cast<FDestructionTestNode*>(Root.GetReference())->TestAddChild(Transition);

		Source = nullptr;
		Target = nullptr;
		Transition = nullptr;
		Root = nullptr;
	}

	// The transition wraps its source in a modifier it creates, the source must still go before its owners
	REQUIRE(GDestructionLog.Num() == 3);

	const int32 RootIndex = FindLogEntry(TEXT("~Root"));
	const int32 SourceIndex = FindLogEntry(TEXT("~Source"));
	const int32 TargetIndex = FindLogEntry(TEXT("~Target"));

	REQUIRE(RootIndex != INDEX_NONE);
	REQUIRE(SourceIndex != INDEX_NONE);
	REQUIRE(TargetIndex != INDEX_NONE);

	CHECK(SourceIndex < RootIndex);
	CHECK(TargetIndex < RootIndex);
}

TEST_CASE("FUAFAnimNode.Destruction.BeginDestroyBeforeDestructor", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;
	using namespace UE::UAF::AnimNodeDestructionTests;

	UObject* HostObject = nullptr;
	FUAFAssetInstance* VariablesOwner = nullptr;
	FUAFAnimNodeReferenceCollector GCReferences;

	GDestructionLog.Reset();

	{
		FUAFAnimGraphUpdateContext Context(HostObject, VariablesOwner, GCReferences, 0.0f);

		FUAFAnimNodePtr Root = MakeAnimNode<FBeginDestroyTestNode>(Context, TEXT("Root"));
		FUAFAnimNodePtr Child = MakeAnimNode<FBeginDestroyTestNode>(Context, TEXT("Child"));

		static_cast<FDestructionTestNode*>(Root.GetReference())->TestAddChild(Child);

		Child = nullptr;
		Root = nullptr;
	}

	// The root begins its destruction first, which releases the child, and is destroyed last
	REQUIRE(GDestructionLog.Num() == 4);
	CHECK(GDestructionLog[0] == TEXT("BeginDestroy:Root"));
	CHECK(GDestructionLog[1] == TEXT("BeginDestroy:Child"));
	CHECK(GDestructionLog[2] == TEXT("~Child"));
	CHECK(GDestructionLog[3] == TEXT("~Root"));
}

TEST_CASE("FUAFAnimNode.Destruction.ExtraReferenceReleasedInBeginDestroy", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;
	using namespace UE::UAF::AnimNodeDestructionTests;

	UObject* HostObject = nullptr;
	FUAFAssetInstance* VariablesOwner = nullptr;
	FUAFAnimNodeReferenceCollector GCReferences;

	GDestructionLog.Reset();

	{
		FUAFAnimGraphUpdateContext Context(HostObject, VariablesOwner, GCReferences, 0.0f);

		FUAFAnimNodePtr Child = MakeAnimNode<FDestructionTestNode>(Context, TEXT("Child"));
		FUAFAnimNodePtr Root = MakeAnimNode<FExtraReferenceTestNode>(Context, TEXT("Root"), Child);

		Child = nullptr;
		Root = nullptr;
	}

	REQUIRE(GDestructionLog.Num() == 2);
	CHECK(GDestructionLog[0] == TEXT("~Child"));
	CHECK(GDestructionLog[1] == TEXT("~Root"));
}

TEST_CASE("FUAFAnimNode.Destruction.CompletedTransitionReleasesSource", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;
	using namespace UE::UAF::AnimNodeDestructionTests;

	UObject* HostObject = nullptr;
	FUAFAssetInstance* VariablesOwner = nullptr;
	FUAFAnimNodeReferenceCollector GCReferences;

	constexpr float Duration = 0.1f;

	GDestructionLog.Reset();

	FUAFAnimNodePtr Transition;

	// Releasing a node needs a live context, this also covers a failed REQUIRE unwinding the test
	ON_SCOPE_EXIT
	{
		FUAFAnimGraphUpdateContext Context(HostObject, VariablesOwner, GCReferences, 0.0f);
		Transition = nullptr;
	};

	{
		FUAFAnimGraphUpdateContext Context(HostObject, VariablesOwner, GCReferences, 0.0f);

		FUAFAnimNodePtr Source = MakeAnimNode<FDestructionTestNode>(Context, TEXT("Source"));
		FUAFAnimNodePtr Target = MakeAnimNode<FDestructionTestNode>(Context, TEXT("Target"));
		Transition = MakeAnimNode<FUAFSimpleTransitionNode>(
			Context, Source, Target, Duration, EAlphaBlendOption::Linear, EUAFTimedTransitionPhaseSync::None);
	}

	// One update long enough to complete the transition. It prunes its source, with the modifier that wraps it.
	{
		FUAFAnimGraphUpdateContext Context(HostObject, VariablesOwner, GCReferences, Duration * 2.0f);
		UpdateGraph(Context, *Transition);
	}

	{
		const IUAFTransitionNode* TransitionNode = Cast<IUAFTransitionNode>(Transition.GetReference());
		REQUIRE(TransitionNode != nullptr);
		REQUIRE(TransitionNode->IsComplete());
		CHECK(Transition->GetChildAt(0) == nullptr);
	}

	REQUIRE(GDestructionLog.Num() == 1);
	CHECK(GDestructionLog[0] == TEXT("~Source"));

	// Only the target is left to release
	{
		FUAFAnimGraphUpdateContext Context(HostObject, VariablesOwner, GCReferences, 0.0f);
		Transition = nullptr;
	}

	REQUIRE(GDestructionLog.Num() == 2);
	CHECK(GDestructionLog[1] == TEXT("~Target"));
}

TEST_CASE("FUAFAnimNode.Destruction.ChildSlotsAreKept", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;
	using namespace UE::UAF::AnimNodeDestructionTests;

	UObject* HostObject = nullptr;
	FUAFAssetInstance* VariablesOwner = nullptr;
	FUAFAnimNodeReferenceCollector GCReferences;

	GDestructionLog.Reset();

	{
		FUAFAnimGraphUpdateContext Context(HostObject, VariablesOwner, GCReferences, 0.0f);

		FUAFAnimNodePtr Root = MakeAnimNode<FChildSlotsTestNode>(Context, TEXT("Root"));
		FDestructionTestNode* RootRaw = static_cast<FDestructionTestNode*>(Root.GetReference());
		RootRaw->TestAddChild(MakeAnimNode<FDestructionTestNode>(Context, TEXT("ChildA")));
		RootRaw->TestAddChild(MakeAnimNode<FDestructionTestNode>(Context, TEXT("ChildB")));

		Root = nullptr;
	}

	// Some nodes index their reserved slots without a bounds check, so the slots must stay until we are destroyed
	REQUIRE(GDestructionLog.Num() == 4);

	const int32 SlotsIndex = FindLogEntry(TEXT("Slots:2,Empty:2"));
	const int32 RootIndex = FindLogEntry(TEXT("~Root"));
	const int32 ChildAIndex = FindLogEntry(TEXT("~ChildA"));
	const int32 ChildBIndex = FindLogEntry(TEXT("~ChildB"));

	REQUIRE(SlotsIndex != INDEX_NONE);
	REQUIRE(RootIndex != INDEX_NONE);
	REQUIRE(ChildAIndex != INDEX_NONE);
	REQUIRE(ChildBIndex != INDEX_NONE);

	CHECK(ChildAIndex < RootIndex);
	CHECK(ChildBIndex < RootIndex);
}

TEST_CASE("FUAFAnimNode.Destruction.BlendSpaceSamplesBeforePlayer", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;
	using namespace UE::UAF::AnimNodeDestructionTests;

	UObject* HostObject = nullptr;
	FUAFAssetInstance* VariablesOwner = nullptr;
	FUAFAnimNodeReferenceCollector GCReferences;

	// The player references this desc, it must outlive the player
	FUAFBlendSpacePlayerNodeDesc Desc;

	GDestructionLog.Reset();

	{
		FUAFAnimGraphUpdateContext Context(HostObject, VariablesOwner, GCReferences, 0.0f);

		FUAFAnimNodePtr Player = MakeAnimNode<FBlendSpacePlayerTestNode>(Context, Desc);
		Player = nullptr;
	}

	// Each sample reads the desc that the player holds for it, so every sample must be gone before the player
	// This includes the inactive sample, which only the sample states of the player keep alive
	REQUIRE(GDestructionLog.Num() == 3);

	const int32 PlayerIndex = FindLogEntry(TEXT("~Player"));
	const int32 ActiveSampleIndex = FindLogEntry(TEXT("~ActiveSample"));
	const int32 InactiveSampleIndex = FindLogEntry(TEXT("~InactiveSample"));

	REQUIRE(PlayerIndex != INDEX_NONE);
	REQUIRE(ActiveSampleIndex != INDEX_NONE);
	REQUIRE(InactiveSampleIndex != INDEX_NONE);

	CHECK(ActiveSampleIndex < PlayerIndex);
	CHECK(InactiveSampleIndex < PlayerIndex);
}
