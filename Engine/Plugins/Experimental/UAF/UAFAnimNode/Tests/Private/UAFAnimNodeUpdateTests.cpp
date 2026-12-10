// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "CoreMinimal.h"
#include "TestHarness.h"

#include "UAFAnimNodeTests.h"
#include "UAF/AnimNodeCore/UAFAnimNode.h"
#include "UAF/AnimNodeCore/UAFAnimNodeInterfaceId.h"
#include "UAF/AnimNodeCore/UAFAnimNodeReferenceCollector.h"
#include "UAF/AnimNodeCore/UAFAnimNodeUpdate.h"
#include "UAF/AnimNodeCore/UAFBlendOutModifierNode.h"
#include "UAF/AnimNodes/UAFDeadBlendTransitionNode.h"
#include "UAF/AnimNodes/UAFInertialBlendTransitionNode.h"
#include "UAF/AnimNodes/UAFSimpleTransitionNode.h"
#include "UAF/AnimNodes/UAFTimedTransitionNode.h"
#include "UAF/AnimNodes/Montage/UAFMontageBlendTransitionNode.h"
#include "UAF/AnimOpCore/UAFAnimOp.h"

#include <catch2/catch_test_macros.hpp>

// ---------------------------------------------------------------------------
// FUAFAnimGraphUpdateContext
// ---------------------------------------------------------------------------

TEST_CASE("FUAFAnimGraphUpdateContext.TLS", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;

	UObject* HostObject = nullptr;
	FUAFAssetInstance* VariablesOwner = nullptr;
	FUAFAnimNodeReferenceCollector GCReferences;
	float DeltaTime = 0.033f;

	CHECK_EQUAL(FUAFAnimGraphUpdateContext::GetCurrentFromTLS(), nullptr);

	{
		FUAFAnimGraphUpdateContext Context(HostObject, VariablesOwner, GCReferences, DeltaTime);
		CHECK_EQUAL(FUAFAnimGraphUpdateContext::GetCurrentFromTLS(), &Context);

		{
			FUAFAnimGraphUpdateContext Context2(HostObject, VariablesOwner, GCReferences, DeltaTime);
			CHECK_EQUAL(FUAFAnimGraphUpdateContext::GetCurrentFromTLS(), &Context2);
		}

		CHECK_EQUAL(FUAFAnimGraphUpdateContext::GetCurrentFromTLS(), &Context);
	}

	CHECK_EQUAL(FUAFAnimGraphUpdateContext::GetCurrentFromTLS(), nullptr);
}

TEST_CASE("FUAFAnimGraphUpdateContext.PlayRate", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;

	UObject* HostObject = nullptr;
	FUAFAssetInstance* VariablesOwner = nullptr;
	FUAFAnimNodeReferenceCollector GCReferences;
	float DeltaTime = 0.033f;

	FUAFAnimGraphUpdateContext Context(HostObject, VariablesOwner, GCReferences, DeltaTime);

	CHECK_EQUAL(Context.GetPlayRate(), 1.0f);
	CHECK_EQUAL(Context.GetDeltaTime(), DeltaTime);

	{
		Context.PushPlayRate(2.0f);

		CHECK_EQUAL(Context.GetPlayRate(), 1.0f * 2.0f);
		CHECK_EQUAL(Context.GetDeltaTime(), DeltaTime * 1.0f * 2.0f);

		{
			Context.PushPlayRate(0.2f);

			CHECK_EQUAL(Context.GetPlayRate(), 1.0f * 2.0f * 0.2f);
			CHECK_EQUAL(Context.GetDeltaTime(), DeltaTime * 1.0f * 2.0f * 0.2f);

			Context.PopPlayRate();
		}

		CHECK_EQUAL(Context.GetPlayRate(), 1.0f * 2.0f);
		CHECK_EQUAL(Context.GetDeltaTime(), DeltaTime * 1.0f * 2.0f);

		Context.PopPlayRate();
	}

	CHECK_EQUAL(Context.GetPlayRate(), 1.0f);
	CHECK_EQUAL(Context.GetDeltaTime(), DeltaTime);
}

TEST_CASE("FUAFAnimGraphUpdateContext.IsBlendingOut", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;

	UObject* HostObject = nullptr;
	FUAFAssetInstance* VariablesOwner = nullptr;
	FUAFAnimNodeReferenceCollector GCReferences;
	float DeltaTime = 0.033f;

	FUAFAnimGraphUpdateContext Context(HostObject, VariablesOwner, GCReferences, DeltaTime);

	CHECK_EQUAL(Context.IsBlendingOut(), false);

	{
		Context.PushIsBlendingOut(false);

		CHECK_EQUAL(Context.IsBlendingOut(), false);

		{
			Context.PushIsBlendingOut(true);

			CHECK_EQUAL(Context.IsBlendingOut(), true);

			{
				// The flag is sticky, a nested push cannot clear it
				Context.PushIsBlendingOut(false);

				CHECK_EQUAL(Context.IsBlendingOut(), true);

				Context.PopIsBlendingOut();
			}

			CHECK_EQUAL(Context.IsBlendingOut(), true);

			Context.PopIsBlendingOut();
		}

		// Popping restores the state the parent scope pushed
		CHECK_EQUAL(Context.IsBlendingOut(), false);

		Context.PopIsBlendingOut();
	}

	CHECK_EQUAL(Context.IsBlendingOut(), false);
}

TEST_CASE("FUAFAnimGraphUpdateContext.DeltaTime", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;

	UObject* HostObject = nullptr;
	FUAFAssetInstance* VariablesOwner = nullptr;
	FUAFAnimNodeReferenceCollector GCReferences;
	float DeltaTime = 0.033f;
	float SubHierarchyDeltaTime = 0.5f;

	FUAFAnimGraphUpdateContext Context(HostObject, VariablesOwner, GCReferences, DeltaTime);

	CHECK_EQUAL(Context.GetUpdateDeltaTime(), DeltaTime);
	CHECK_EQUAL(Context.GetDeltaTime(), DeltaTime);

	{
		// A pushed delta time replaces the graph's, rather than combining with it
		Context.PushDeltaTime(SubHierarchyDeltaTime);

		CHECK_EQUAL(Context.GetUpdateDeltaTime(), SubHierarchyDeltaTime);
		CHECK_EQUAL(Context.GetDeltaTime(), SubHierarchyDeltaTime);

		{
			Context.PushDeltaTime(0.25f);

			CHECK_EQUAL(Context.GetUpdateDeltaTime(), 0.25f);
			CHECK_EQUAL(Context.GetDeltaTime(), 0.25f);

			Context.PopDeltaTime();
		}

		CHECK_EQUAL(Context.GetUpdateDeltaTime(), SubHierarchyDeltaTime);
		CHECK_EQUAL(Context.GetDeltaTime(), SubHierarchyDeltaTime);

		Context.PopDeltaTime();
	}

	CHECK_EQUAL(Context.GetUpdateDeltaTime(), DeltaTime);
	CHECK_EQUAL(Context.GetDeltaTime(), DeltaTime);
}

TEST_CASE("FUAFAnimGraphUpdateContext.DeltaTimeWithPlayRate", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;

	UObject* HostObject = nullptr;
	FUAFAssetInstance* VariablesOwner = nullptr;
	FUAFAnimNodeReferenceCollector GCReferences;
	float DeltaTime = 0.033f;
	float SubHierarchyDeltaTime = 0.5f;

	FUAFAnimGraphUpdateContext Context(HostObject, VariablesOwner, GCReferences, DeltaTime);

	// A play rate already in effect keeps scaling a delta time pushed underneath it
	Context.PushPlayRate(2.0f);
	CHECK_EQUAL(Context.GetDeltaTime(), DeltaTime * 2.0f);

	{
		Context.PushDeltaTime(SubHierarchyDeltaTime);

		CHECK_EQUAL(Context.GetUpdateDeltaTime(), SubHierarchyDeltaTime);
		CHECK_EQUAL(Context.GetDeltaTime(), SubHierarchyDeltaTime * 2.0f);

		// A play rate pushed inside scales the pushed delta time, not the graph's
		{
			Context.PushPlayRate(0.5f);

			CHECK_EQUAL(Context.GetPlayRate(), 2.0f * 0.5f);
			CHECK_EQUAL(Context.GetDeltaTime(), SubHierarchyDeltaTime * 2.0f * 0.5f);

			Context.PopPlayRate();
		}

		CHECK_EQUAL(Context.GetDeltaTime(), SubHierarchyDeltaTime * 2.0f);

		Context.PopDeltaTime();
	}

	CHECK_EQUAL(Context.GetUpdateDeltaTime(), DeltaTime);
	CHECK_EQUAL(Context.GetDeltaTime(), DeltaTime * 2.0f);

	Context.PopPlayRate();

	CHECK_EQUAL(Context.GetDeltaTime(), DeltaTime);
}

// ---------------------------------------------------------------------------
// UpdateGraph
//
// The helpers below build small synthetic anim graphs out of FTestNode (and
// optionally FTestInterfaceNode) so we can observe traversal order, flag
// propagation, AnimOp queueing, and interface queries through UpdateGraph.
// ---------------------------------------------------------------------------

namespace UE::UAF::UpdateGraphTests
{
	// What was observed at a single PreUpdate/PostUpdate visit
	struct FNodeVisit
	{
		int32 NodeId = 0;
		const TCHAR* Phase = nullptr;	// TEXT("Pre") or TEXT("Post")
		bool bIsBlendingOut = false;
	};

	// Shared trace recorder that all FTestNode instances append into
	struct FNodeTrace
	{
		TArray<FNodeVisit> Visits;
	};

	// A simple test interface used to validate interface queries
	struct ITestNodeInterface
	{
		// Unique interface id for this test interface
		static constexpr FUAFAnimNodeInterfaceId InterfaceId = FUAFAnimNodeInterfaceId::MakeFromString(TEXT("UAFAnimNodeUpdateTests::ITestNodeInterface"));

		virtual ~ITestNodeInterface() = default;

		// Returns the tag value the test seeded into the implementing node
		virtual int32 GetTag() const = 0;
	};

	// A minimal FUAFAnimNode subclass that records every Pre/PostUpdate call
	// into a shared trace and owns its own Pre/Post AnimOp instances so that
	// AnimOp ordering can be checked by pointer identity.
	class FTestNode : public FUAFAnimNode
	{
	public:
		FTestNode(FUAFAnimGraphUpdateContext& Context, int32 InNodeId, FNodeTrace& InTrace)
			: FUAFAnimNode(Context)
			, PreOp()
			, PostOp()
			, NodeId(InNodeId)
			, Trace(&InTrace)
		{
			InitializeAs<FTestNode>(Context);

			// All test nodes default to producing both a Pre and a Post AnimOp.
			// This also satisfies the "leaf nodes must have a PostAnimOp" invariant.
			SetPreAnimOp(&PreOp);
			SetPostAnimOp(&PostOp);
		}

		// Test-only accessor: exposes the protected AddChild so tests can build graphs
		void TestAddChild(const FUAFAnimNodePtr& Child)
		{
			AddChild(Child);

			// Our PostOp consumes every children we have
			PostOp = Tests::FUAFDummyPostAnimOp(GetNumChildren());
		}

		// Test-only accessor: clears the PreAnimOp before this node updates
		void TestClearPreAnimOp()
		{
			SetPreAnimOp(nullptr);
		}

		// Addressable AnimOp storage owned by the node so tests can compare by pointer
		Tests::FUAFDummyPreAnimOp PreOp;
		Tests::FUAFDummyPostAnimOp PostOp;

		int32 NodeId = 0;
		FNodeTrace* Trace = nullptr;

	protected:
		virtual void PreUpdate(FUAFAnimGraphUpdateContext& Context) override
		{
			Trace->Visits.Add({ NodeId, TEXT("Pre"), Context.IsBlendingOut() });
		}

		virtual void PostUpdate(FUAFAnimGraphUpdateContext& Context) override
		{
			Trace->Visits.Add({ NodeId, TEXT("Post"), Context.IsBlendingOut() });
		}
	};

	// A test node that implements ITestNodeInterface by overriding GetInterface.
	// Used to validate the interface-query plumbing on the base type.
	class FTestInterfaceNode : public FUAFAnimNode, public ITestNodeInterface
	{
	public:
		FTestInterfaceNode(FUAFAnimGraphUpdateContext& Context, int32 InTag)
			: FUAFAnimNode(Context)
			, PostOp()
			, Tag(InTag)
		{
			InitializeAs<FTestInterfaceNode>(Context);
			// Leaf nodes must have a PostAnimOp
			SetPostAnimOp(&PostOp);
		}

		virtual void* GetInterface(FUAFAnimNodeInterfaceId Id, FUAFAnimNodeVisitorStack& VisitorStack) override
		{
			if (Id == ITestNodeInterface::InterfaceId)
			{
				return static_cast<ITestNodeInterface*>(this);
			}
			return FUAFAnimNode::GetInterface(Id, VisitorStack);
		}

		virtual int32 GetTag() const override
		{
			return Tag;
		}

		Tests::FUAFDummyPostAnimOp PostOp;
		int32 Tag = 0;
	};

	// A timed transition subclass that manages its own source through the protected setter
	class FTestTimedTransitionNode : public FUAFTimedTransitionNode
	{
	public:
		FTestTimedTransitionNode(FUAFAnimGraphUpdateContext& Context, FUAFAnimNodePtr InSource, FUAFAnimNodePtr InTarget, float InDuration)
			: FUAFTimedTransitionNode(Context, InSource, InTarget, InDuration, EAlphaBlendOption::Linear)
		{
			InitializeAs<FTestTimedTransitionNode>(Context);
		}

		// Test-only accessor: exposes the protected SetSource
		void TestSetSource(FUAFAnimGraphUpdateContext& Context, const FUAFAnimNodePtr& NewSource)
		{
			SetSource(Context, NewSource);
		}
	};
}

TEST_CASE("UpdateGraph.PreAndPostUpdateOrder", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;
	using namespace UE::UAF::UpdateGraphTests;

	UObject* HostObject = nullptr;
	FUAFAssetInstance* VariablesOwner = nullptr;
	FUAFAnimNodeReferenceCollector GCReferences;

	FNodeTrace Trace;
	FUAFAnimNodePtr Root;

	// Construct our graph
	{
		FUAFAnimGraphUpdateContext Context(HostObject, VariablesOwner, GCReferences, 0.033f);

		// Build tree:  Root [ A [ A1, A2 ], B ]
		Root = MakeAnimNode<FTestNode>(Context, 0, Trace);
		FUAFAnimNodePtr A = MakeAnimNode<FTestNode>(Context, 1, Trace);
		FUAFAnimNodePtr A1 = MakeAnimNode<FTestNode>(Context, 2, Trace);
		FUAFAnimNodePtr A2 = MakeAnimNode<FTestNode>(Context, 3, Trace);
		FUAFAnimNodePtr B = MakeAnimNode<FTestNode>(Context, 4, Trace);

		static_cast<FTestNode*>(A.GetReference())->TestAddChild(A1);
		static_cast<FTestNode*>(A.GetReference())->TestAddChild(A2);
		static_cast<FTestNode*>(Root.GetReference())->TestAddChild(A);
		static_cast<FTestNode*>(Root.GetReference())->TestAddChild(B);
	}

	// Update
	{
		FUAFAnimGraphUpdateContext Context(HostObject, VariablesOwner, GCReferences, 0.033f);
		UpdateGraph(Context, *Root);
	}

	REQUIRE(Trace.Visits.Num() == 10);

	// Expected DFS in addition order: Pre(Root), Pre(A), Pre(A1), Post(A1),
	// Pre(A2), Post(A2), Post(A), Pre(B), Post(B), Post(Root)
	const int32 ExpectedIds[10]     = { 0, 1, 2, 2, 3, 3, 1, 4, 4, 0 };
	const TCHAR* ExpectedPhases[10] = {
		TEXT("Pre"), TEXT("Pre"), TEXT("Pre"), TEXT("Post"), TEXT("Pre"),
		TEXT("Post"), TEXT("Post"), TEXT("Pre"), TEXT("Post"), TEXT("Post")
	};
	for (int32 VisitIndex = 0; VisitIndex < 10; ++VisitIndex)
	{
		CHECK_EQUAL(Trace.Visits[VisitIndex].NodeId, ExpectedIds[VisitIndex]);
		CHECK_EQUAL(FCString::Strcmp(Trace.Visits[VisitIndex].Phase, ExpectedPhases[VisitIndex]), 0);
	}

	// Graph destruction
	{
		FUAFAnimGraphUpdateContext Context(HostObject, VariablesOwner, GCReferences, 0.0f);
		Root = nullptr;
	}
}

// A blend out modifier marks the sub-hierarchy it wraps, and only that sub-hierarchy.
// Build: Root [ Modifier [ Mid [ Leaf ] ], Sibling ]
// The modifier records nothing, so the trace holds Root, Mid, Leaf and Sibling.
TEST_CASE("UpdateGraph.IsBlendingOutScope", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;
	using namespace UE::UAF::UpdateGraphTests;

	UObject* HostObject = nullptr;
	FUAFAssetInstance* VariablesOwner = nullptr;
	FUAFAnimNodeReferenceCollector GCReferences;

	// Node ids in the order the traversal visits them, paired with the flag each visit must observe
	const int32 ExpectedIds[8] = { 0, 1, 2, 2, 1, 3, 3, 0 };
	const TCHAR* ExpectedPhases[8] = {
		TEXT("Pre"), TEXT("Pre"), TEXT("Pre"), TEXT("Post"),
		TEXT("Post"), TEXT("Pre"), TEXT("Post"), TEXT("Post")
	};

	// Case 1: the modifier is blending out, only the sub-hierarchy it wraps observes the flag
	{
		FNodeTrace Trace;
		FUAFAnimNodePtr Root;

		// Construct our graph
		{
			FUAFAnimGraphUpdateContext Context(HostObject, VariablesOwner, GCReferences, 0.033f);

			Root = MakeAnimNode<FTestNode>(Context, 0, Trace);
			FUAFAnimNodePtr Modifier = MakeAnimNode<FUAFBlendOutModifierNode>(Context);
			FUAFAnimNodePtr Mid = MakeAnimNode<FTestNode>(Context, 1, Trace);
			FUAFAnimNodePtr Leaf = MakeAnimNode<FTestNode>(Context, 2, Trace);
			FUAFAnimNodePtr Sibling = MakeAnimNode<FTestNode>(Context, 3, Trace);

			FUAFBlendOutModifierNode* ModifierRaw = static_cast<FUAFBlendOutModifierNode*>(Modifier.GetReference());
			ModifierRaw->SetIsBlendingOut(true);
			ModifierRaw->SetWrappedNode(Mid);

			static_cast<FTestNode*>(Mid.GetReference())->TestAddChild(Leaf);
			static_cast<FTestNode*>(Root.GetReference())->TestAddChild(Modifier);
			static_cast<FTestNode*>(Root.GetReference())->TestAddChild(Sibling);
		}

		{
			FUAFAnimGraphUpdateContext Context(HostObject, VariablesOwner, GCReferences, 0.033f);
			UpdateGraph(Context, *Root);
		}

		// Mid and Leaf sit under the modifier, Root and Sibling sit outside of it
		const bool ExpectedFlags[8] = { false, true, true, true, true, false, false, false };

		REQUIRE(Trace.Visits.Num() == 8);
		for (int32 VisitIndex = 0; VisitIndex < 8; ++VisitIndex)
		{
			CHECK_EQUAL(Trace.Visits[VisitIndex].NodeId, ExpectedIds[VisitIndex]);
			CHECK_EQUAL(FCString::Strcmp(Trace.Visits[VisitIndex].Phase, ExpectedPhases[VisitIndex]), 0);
			CHECK_EQUAL(Trace.Visits[VisitIndex].bIsBlendingOut, ExpectedFlags[VisitIndex]);
		}

		// Graph destruction
		{
			FUAFAnimGraphUpdateContext Context(HostObject, VariablesOwner, GCReferences, 0.0f);
			Root = nullptr;
		}
	}

	// Case 2: the modifier is not blending out, no node observes the flag
	{
		FNodeTrace Trace;
		FUAFAnimNodePtr Root;

		// Construct our graph
		{
			FUAFAnimGraphUpdateContext Context(HostObject, VariablesOwner, GCReferences, 0.033f);

			Root = MakeAnimNode<FTestNode>(Context, 0, Trace);
			FUAFAnimNodePtr Modifier = MakeAnimNode<FUAFBlendOutModifierNode>(Context);
			FUAFAnimNodePtr Mid = MakeAnimNode<FTestNode>(Context, 1, Trace);
			FUAFAnimNodePtr Leaf = MakeAnimNode<FTestNode>(Context, 2, Trace);
			FUAFAnimNodePtr Sibling = MakeAnimNode<FTestNode>(Context, 3, Trace);

			FUAFBlendOutModifierNode* ModifierRaw = static_cast<FUAFBlendOutModifierNode*>(Modifier.GetReference());
			ModifierRaw->SetIsBlendingOut(false);
			ModifierRaw->SetWrappedNode(Mid);

			static_cast<FTestNode*>(Mid.GetReference())->TestAddChild(Leaf);
			static_cast<FTestNode*>(Root.GetReference())->TestAddChild(Modifier);
			static_cast<FTestNode*>(Root.GetReference())->TestAddChild(Sibling);
		}

		{
			FUAFAnimGraphUpdateContext Context(HostObject, VariablesOwner, GCReferences, 0.033f);
			UpdateGraph(Context, *Root);
		}

		REQUIRE(Trace.Visits.Num() == 8);
		for (int32 VisitIndex = 0; VisitIndex < 8; ++VisitIndex)
		{
			CHECK_EQUAL(Trace.Visits[VisitIndex].NodeId, ExpectedIds[VisitIndex]);
			CHECK_EQUAL(FCString::Strcmp(Trace.Visits[VisitIndex].Phase, ExpectedPhases[VisitIndex]), 0);
			CHECK_EQUAL(Trace.Visits[VisitIndex].bIsBlendingOut, false);
		}

		// Graph destruction
		{
			FUAFAnimGraphUpdateContext Context(HostObject, VariablesOwner, GCReferences, 0.0f);
			Root = nullptr;
		}
	}
}

// A transition wraps its source in a blend out modifier, so the source's parent is that modifier rather
// than the transition. Every node that walks upward to find the node driving it has to skip modifiers,
// which requires this node to report itself as one.
// FUAFAnimNode.GetParent.SearchMode in UAFAnimNodeTests.cpp covers the search modes themselves.
TEST_CASE("FUAFBlendOutModifierNode.IsModifier", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;
	using namespace UE::UAF::UpdateGraphTests;

	UObject* HostObject = nullptr;
	FUAFAssetInstance* VariablesOwner = nullptr;
	FUAFAnimNodeReferenceCollector GCReferences;

	FNodeTrace Trace;
	FUAFAnimNodePtr Root;
	FUAFAnimNodePtr Modifier;
	FUAFAnimNodePtr Leaf;

	// Build: Root [ Modifier [ Leaf ] ]
	{
		FUAFAnimGraphUpdateContext Context(HostObject, VariablesOwner, GCReferences, 0.033f);

		Root = MakeAnimNode<FTestNode>(Context, 0, Trace);
		Modifier = MakeAnimNode<FUAFBlendOutModifierNode>(Context);
		Leaf = MakeAnimNode<FTestNode>(Context, 1, Trace);

		static_cast<FUAFBlendOutModifierNode*>(Modifier.GetReference())->SetWrappedNode(Leaf);
		static_cast<FTestNode*>(Root.GetReference())->TestAddChild(Modifier);
	}

	CHECK_EQUAL(Modifier->IsModifier(), true);

	// The raw parent of the wrapped pose is the modifier, the node driving it sits one level higher
	CHECK_EQUAL(Leaf->GetParent(), Modifier.GetReference());
	CHECK_EQUAL(Leaf->GetParent(EUAFAnimNodeSearchMode::StopAtNonModifier), Root.GetReference());

	// Graph destruction
	{
		FUAFAnimGraphUpdateContext Context(HostObject, VariablesOwner, GCReferences, 0.0f);
		Leaf = nullptr;
		Modifier = nullptr;
		Root = nullptr;
	}
}

// A completed transition tells the container above it that it can be pruned. When a transition is the
// source of another transition, the blend out modifier sits between them. Walking to the raw parent makes
// the inner transition notify itself, and the outer one never prunes it.
TEST_CASE("UpdateGraph.NestedTransitionPruning", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;
	using namespace UE::UAF::UpdateGraphTests;

	UObject* HostObject = nullptr;
	FUAFAssetInstance* VariablesOwner = nullptr;
	FUAFAnimNodeReferenceCollector GCReferences;

	FNodeTrace Trace;
	FUAFAnimNodePtr Outer;
	FUAFAnimNodePtr InnerTarget;

	constexpr float InnerDuration = 0.1f;
	constexpr float OuterDuration = 10.0f;

	// Build: Outer [ Inner [ InnerSource, InnerTarget ], OuterTarget ]
	// The inner transition finishes long before the outer one, so the outer one has to prune it mid-blend.
	{
		FUAFAnimGraphUpdateContext Context(HostObject, VariablesOwner, GCReferences, 0.033f);

		FUAFAnimNodePtr InnerSource = MakeAnimNode<FTestNode>(Context, 1, Trace);
		InnerTarget = MakeAnimNode<FTestNode>(Context, 2, Trace);
		FUAFAnimNodePtr OuterTarget = MakeAnimNode<FTestNode>(Context, 3, Trace);

		FUAFAnimNodePtr Inner = MakeAnimNode<FUAFSimpleTransitionNode>(
			Context, InnerSource, InnerTarget, InnerDuration, EAlphaBlendOption::Linear, EUAFTimedTransitionPhaseSync::None);

		Outer = MakeAnimNode<FUAFSimpleTransitionNode>(
			Context, Inner, OuterTarget, OuterDuration, EAlphaBlendOption::Linear, EUAFTimedTransitionPhaseSync::None);

		IUAFTransitionNode* OuterTransition = Cast<IUAFTransitionNode>(Outer.GetReference());
		REQUIRE(OuterTransition != nullptr);
		CHECK_EQUAL(OuterTransition->GetSource(), Inner);
	}

	// One update long enough to complete the inner transition. It prunes its own source and reports to the
	// container above it. Reaching the container walks through the outer transition's blend out modifier.
	{
		FUAFAnimGraphUpdateContext Context(HostObject, VariablesOwner, GCReferences, InnerDuration * 2.0f);
		UpdateGraph(Context, *Outer);
	}

	// A second update, where the outer transition acts on the notification
	{
		FUAFAnimGraphUpdateContext Context(HostObject, VariablesOwner, GCReferences, 0.033f);
		UpdateGraph(Context, *Outer);
	}

	// The outer transition replaced the finished inner transition with the pose it resolved to
	{
		IUAFTransitionNode* OuterTransition = Cast<IUAFTransitionNode>(Outer.GetReference());
		REQUIRE(OuterTransition != nullptr);
		CHECK_EQUAL(OuterTransition->GetSource(), InnerTarget);

		// The outer transition is still blending, so it kept its own target
		CHECK_EQUAL(OuterTransition->IsComplete(), false);
	}

	// Graph destruction
	{
		FUAFAnimGraphUpdateContext Context(HostObject, VariablesOwner, GCReferences, 0.0f);
		InnerTarget = nullptr;
		Outer = nullptr;
	}
}

// A completed transition drops its source. The blend out modifier wraps that source, so the transition must
// report an invalid source rather than the stand-in pose a modifier holds when it wraps nothing.
TEST_CASE("UpdateGraph.CompletedTransitionHasNoSource", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;
	using namespace UE::UAF::UpdateGraphTests;

	UObject* HostObject = nullptr;
	FUAFAssetInstance* VariablesOwner = nullptr;
	FUAFAnimNodeReferenceCollector GCReferences;

	FNodeTrace Trace;
	FUAFAnimNodePtr Transition;
	FUAFAnimNodePtr Source;
	FUAFAnimNodePtr Target;

	constexpr float Duration = 0.1f;

	{
		FUAFAnimGraphUpdateContext Context(HostObject, VariablesOwner, GCReferences, 0.033f);

		Source = MakeAnimNode<FTestNode>(Context, 1, Trace);
		Target = MakeAnimNode<FTestNode>(Context, 2, Trace);

		Transition = MakeAnimNode<FUAFSimpleTransitionNode>(
			Context, Source, Target, Duration, EAlphaBlendOption::Linear, EUAFTimedTransitionPhaseSync::None);

		IUAFTransitionNode* TransitionNode = Cast<IUAFTransitionNode>(Transition.GetReference());
		REQUIRE(TransitionNode != nullptr);

		// While blending, the source reads back through the modifier
		CHECK_EQUAL(TransitionNode->GetSource(), Source);
		CHECK_EQUAL(TransitionNode->IsComplete(), false);
	}

	// One update long enough to complete the transition, which prunes the source
	{
		FUAFAnimGraphUpdateContext Context(HostObject, VariablesOwner, GCReferences, Duration * 2.0f);
		UpdateGraph(Context, *Transition);
	}

	{
		IUAFTransitionNode* TransitionNode = Cast<IUAFTransitionNode>(Transition.GetReference());
		REQUIRE(TransitionNode != nullptr);

		CHECK_EQUAL(TransitionNode->IsComplete(), true);
		CHECK_EQUAL(TransitionNode->GetSource().IsValid(), false);

		// Only the source goes away, the transition resolved to its target
		CHECK_EQUAL(TransitionNode->GetTarget(), Target);
	}

	// Graph destruction
	{
		FUAFAnimGraphUpdateContext Context(HostObject, VariablesOwner, GCReferences, 0.0f);
		Source = nullptr;
		Target = nullptr;
		Transition = nullptr;
	}
}

namespace UE::UAF::UpdateGraphTests
{
	// Updates the graph as if an ancestor scaled its play rate
	static void UpdateGraphAtPlayRate(FUAFAnimNode& Root, FUAFAnimNodeReferenceCollector& GCReferences, float DeltaTime, float PlayRate)
	{
		FUAFAnimGraphUpdateContext Context(nullptr, nullptr, GCReferences, DeltaTime);
		Context.PushPlayRate(PlayRate);
		UpdateGraph(Context, Root);
		Context.PopPlayRate();
	}

	// Child index of the target in a timed transition
	static constexpr int32 TransitionTargetChildIndex = 1;
}

// A negative play rate plays the source and target backwards, but the transition still has to move
// forward or it never completes.
TEST_CASE("UpdateGraph.TimedTransitionCompletesWithNegativePlayRate", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;
	using namespace UE::UAF::UpdateGraphTests;

	FUAFAnimNodeReferenceCollector GCReferences;

	FNodeTrace Trace;
	FUAFAnimNodePtr Transition;
	FUAFAnimNodePtr Source;
	FUAFAnimNodePtr Target;

	constexpr float Duration = 0.1f;
	constexpr float DeltaTime = 0.06f;

	{
		FUAFAnimGraphUpdateContext Context(nullptr, nullptr, GCReferences, 0.0f);

		Source = MakeAnimNode<FTestNode>(Context, 1, Trace);
		Target = MakeAnimNode<FTestNode>(Context, 2, Trace);

		Transition = MakeAnimNode<FUAFSimpleTransitionNode>(
			Context, Source, Target, Duration, EAlphaBlendOption::Linear, EUAFTimedTransitionPhaseSync::None);
	}

	IUAFTransitionNode* TransitionNode = Cast<IUAFTransitionNode>(Transition.GetReference());
	REQUIRE(TransitionNode != nullptr);

	UpdateGraphAtPlayRate(*Transition, GCReferences, DeltaTime, -1.0f);

	CHECK_FALSE(TransitionNode->IsComplete());
	CHECK(FMath::IsNearlyEqual(Transition->GetChildBlendWeight(TransitionTargetChildIndex), DeltaTime / Duration, UE_KINDA_SMALL_NUMBER));

	UpdateGraphAtPlayRate(*Transition, GCReferences, DeltaTime, -1.0f);

	CHECK(TransitionNode->IsComplete());
	CHECK_EQUAL(TransitionNode->GetTarget(), Target);

	// Graph destruction
	{
		FUAFAnimGraphUpdateContext Context(nullptr, nullptr, GCReferences, 0.0f);
		Source = nullptr;
		Target = nullptr;
		Transition = nullptr;
	}
}

// A play rate of zero freezes the transition along with its source and target. It resumes where it left
// off once time flows again.
TEST_CASE("UpdateGraph.TimedTransitionFreezesWithZeroPlayRate", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;
	using namespace UE::UAF::UpdateGraphTests;

	FUAFAnimNodeReferenceCollector GCReferences;

	FNodeTrace Trace;
	FUAFAnimNodePtr Transition;
	FUAFAnimNodePtr Source;
	FUAFAnimNodePtr Target;

	constexpr float Duration = 0.1f;
	constexpr float DeltaTime = 0.06f;

	{
		FUAFAnimGraphUpdateContext Context(nullptr, nullptr, GCReferences, 0.0f);

		Source = MakeAnimNode<FTestNode>(Context, 1, Trace);
		Target = MakeAnimNode<FTestNode>(Context, 2, Trace);

		Transition = MakeAnimNode<FUAFSimpleTransitionNode>(
			Context, Source, Target, Duration, EAlphaBlendOption::Linear, EUAFTimedTransitionPhaseSync::None);
	}

	IUAFTransitionNode* TransitionNode = Cast<IUAFTransitionNode>(Transition.GetReference());
	REQUIRE(TransitionNode != nullptr);

	for (int32 UpdateIndex = 0; UpdateIndex < 3; ++UpdateIndex)
	{
		UpdateGraphAtPlayRate(*Transition, GCReferences, DeltaTime, 0.0f);

		CHECK_FALSE(TransitionNode->IsComplete());
		CHECK_EQUAL(Transition->GetChildBlendWeight(TransitionTargetChildIndex), 0.0f);
	}

	UpdateGraphAtPlayRate(*Transition, GCReferences, DeltaTime, 1.0f);

	CHECK_FALSE(TransitionNode->IsComplete());
	CHECK(FMath::IsNearlyEqual(Transition->GetChildBlendWeight(TransitionTargetChildIndex), DeltaTime / Duration, UE_KINDA_SMALL_NUMBER));

	UpdateGraphAtPlayRate(*Transition, GCReferences, DeltaTime, 1.0f);

	CHECK(TransitionNode->IsComplete());

	// Graph destruction
	{
		FUAFAnimGraphUpdateContext Context(nullptr, nullptr, GCReferences, 0.0f);
		Source = nullptr;
		Target = nullptr;
		Transition = nullptr;
	}
}

// The dead blend and inertial transitions estimate pose velocities from the time between the poses they
// record. A backwards pose still moves forward in time, so that delta must stay positive or the velocities
// point the wrong way.
TEST_CASE("UpdateGraph.PoseRecordingTransitionsUsePositiveDeltaTimeWithNegativePlayRate", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;
	using namespace UE::UAF::UpdateGraphTests;

	FUAFAnimNodeReferenceCollector GCReferences;

	FNodeTrace Trace;
	FUAFAnimNodePtr DeadBlend;
	FUAFAnimNodePtr Inertial;

	constexpr float Duration = 1.0f;
	constexpr float DeltaTime = 0.033f;

	{
		FUAFAnimGraphUpdateContext Context(nullptr, nullptr, GCReferences, 0.0f);

		DeadBlend = MakeAnimNode<FUAFDeadBlendTransitionNode>(
			Context, MakeAnimNode<FTestNode>(Context, 1, Trace), MakeAnimNode<FTestNode>(Context, 2, Trace), Duration, EAlphaBlendOption::Linear);
		Inertial = MakeAnimNode<FUAFInertialBlendTransitionNode>(
			Context, MakeAnimNode<FTestNode>(Context, 3, Trace), MakeAnimNode<FTestNode>(Context, 4, Trace), Duration);
	}

	// The first update records the previous pose, the second records the current pose
	for (int32 UpdateIndex = 0; UpdateIndex < 2; ++UpdateIndex)
	{
		UpdateGraphAtPlayRate(*DeadBlend, GCReferences, DeltaTime, -1.0f);
		UpdateGraphAtPlayRate(*Inertial, GCReferences, DeltaTime, -1.0f);
	}

	const FUAFDeadBlendTransitionNode* DeadBlendNode = static_cast<const FUAFDeadBlendTransitionNode*>(DeadBlend.GetReference());
	CHECK_EQUAL(DeadBlendNode->PrevDeltaTime, DeltaTime);
	CHECK_EQUAL(DeadBlendNode->CurrDeltaTime, DeltaTime);

	const FUAFInertialBlendTransitionNode* InertialNode = static_cast<const FUAFInertialBlendTransitionNode*>(Inertial.GetReference());
	CHECK_EQUAL(InertialNode->PrevDeltaTime, DeltaTime);
	CHECK_EQUAL(InertialNode->CurrDeltaTime, DeltaTime);

	// Graph destruction
	{
		FUAFAnimGraphUpdateContext Context(nullptr, nullptr, GCReferences, 0.0f);
		DeadBlend = nullptr;
		Inertial = nullptr;
	}
}

// ReleaseSource drops the blend out modifier that wraps the source. The modifier is only queued for
// destruction, so the released source must not point to it or it cannot be handed to a new parent.
TEST_CASE("UpdateGraph.ReleasedSourceCanBeReparented", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;
	using namespace UE::UAF::UpdateGraphTests;

	UObject* HostObject = nullptr;
	FUAFAssetInstance* VariablesOwner = nullptr;
	FUAFAnimNodeReferenceCollector GCReferences;

	FNodeTrace Trace;
	FUAFAnimNodePtr Transition;
	FUAFAnimNodePtr Source;
	FUAFAnimNodePtr Target;
	FUAFAnimNodePtr NewOwner;

	// A montage transition keeps its source when it completes, unlike a timed transition that drops it
	{
		FUAFAnimGraphUpdateContext Context(HostObject, VariablesOwner, GCReferences, 0.033f);

		Source = MakeAnimNode<FTestNode>(Context, 1, Trace);
		Target = MakeAnimNode<FTestNode>(Context, 2, Trace);

		Transition = MakeAnimNode<FUAFMontageBlendTransitionNode>(Context, Source, Target, /*InMontageInstanceID*/ 0);

		CHECK(Source->GetParent() != nullptr);
	}

	// Without montage slot data the transition resolves back to its source
	{
		FUAFAnimGraphUpdateContext Context(HostObject, VariablesOwner, GCReferences, 0.033f);
		UpdateGraph(Context, *Transition);
	}

	// Release and re-parent within one update, before the context destroys the modifier
	{
		FUAFAnimGraphUpdateContext Context(HostObject, VariablesOwner, GCReferences, 0.033f);

		IUAFTransitionNode* TransitionNode = Cast<IUAFTransitionNode>(Transition.GetReference());
		REQUIRE(TransitionNode != nullptr);
		REQUIRE(TransitionNode->IsComplete());

		const FUAFAnimNodePtr ReleasedSource = TransitionNode->ReleaseSource();
		CHECK_EQUAL(ReleasedSource, Source);
		REQUIRE(Source->GetParent() == nullptr);

		NewOwner = MakeAnimNode<FTestNode>(Context, 3, Trace);
		static_cast<FTestNode*>(NewOwner.GetReference())->TestAddChild(Source);
	}

	// Destroying the modifier must leave the new parent intact
	CHECK_EQUAL(Source->GetParent(), NewOwner.GetReference());

	// Graph destruction
	{
		FUAFAnimGraphUpdateContext Context(HostObject, VariablesOwner, GCReferences, 0.0f);
		Source = nullptr;
		Target = nullptr;
		Transition = nullptr;
		NewOwner = nullptr;
	}
}

// Clearing the source of a transition that is still blending drops the blend out modifier that wraps it. The modifier is
// only queued for destruction, so a source taken out with GetSource must not point to it or it cannot be handed to a new parent.
TEST_CASE("UpdateGraph.ClearedSourceCanBeReparented", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;
	using namespace UE::UAF::UpdateGraphTests;

	UObject* HostObject = nullptr;
	FUAFAssetInstance* VariablesOwner = nullptr;
	FUAFAnimNodeReferenceCollector GCReferences;

	FNodeTrace Trace;
	FUAFAnimNodePtr Transition;
	FUAFAnimNodePtr Source;
	FUAFAnimNodePtr Target;
	FUAFAnimNodePtr NewSource;
	FUAFAnimNodePtr NewTransition;

	{
		FUAFAnimGraphUpdateContext Context(HostObject, VariablesOwner, GCReferences, 0.033f);

		Source = MakeAnimNode<FTestNode>(Context, 1, Trace);
		Target = MakeAnimNode<FTestNode>(Context, 2, Trace);

		Transition = MakeAnimNode<FTestTimedTransitionNode>(Context, Source, Target, /*InDuration*/ 1.0f);

		CHECK(Source->GetParent() != nullptr);
	}

	// Clear and re-parent within one update, before the context destroys the modifier
	{
		FUAFAnimGraphUpdateContext Context(HostObject, VariablesOwner, GCReferences, 0.033f);

		FTestTimedTransitionNode* TransitionNode = static_cast<FTestTimedTransitionNode*>(Transition.GetReference());
		REQUIRE(!TransitionNode->IsComplete());

		const FUAFAnimNodePtr ClearedSource = TransitionNode->GetSource();
		CHECK_EQUAL(ClearedSource, Source);

		TransitionNode->TestSetSource(Context, nullptr);
		CHECK(TransitionNode->GetSource() == nullptr);
		REQUIRE(Source->GetParent() == nullptr);

		NewSource = MakeAnimNode<FTestNode>(Context, 3, Trace);
		NewTransition = MakeAnimNode<FTestTimedTransitionNode>(Context, NewSource, Source, /*InDuration*/ 1.0f);
		TransitionNode->TestSetSource(Context, NewTransition);
	}

	// Destroying the modifier must leave the new parent intact
	CHECK_EQUAL(Source->GetParent(), NewTransition.GetReference());
	CHECK_EQUAL(static_cast<FTestTimedTransitionNode*>(Transition.GetReference())->GetSource(), NewTransition);

	// Graph destruction
	{
		FUAFAnimGraphUpdateContext Context(HostObject, VariablesOwner, GCReferences, 0.0f);
		Source = nullptr;
		Target = nullptr;
		Transition = nullptr;
		NewSource = nullptr;
		NewTransition = nullptr;
	}
}

TEST_CASE("UpdateGraph.AnimOpOrder", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;
	using namespace UE::UAF::UpdateGraphTests;

	UObject* HostObject = nullptr;
	FUAFAssetInstance* VariablesOwner = nullptr;
	FUAFAnimNodeReferenceCollector GCReferences;

	FNodeTrace Trace;
	FUAFAnimNodePtr Root;

	FTestNode* RootRaw = nullptr;
	FTestNode* ARaw = nullptr;
	FTestNode* A1Raw = nullptr;
	FTestNode* A2Raw = nullptr;
	FTestNode* BRaw = nullptr;

	// Construct our graph
	{
		FUAFAnimGraphUpdateContext Context(HostObject, VariablesOwner, GCReferences, 0.033f);

		// Build tree:  Root [ A [ A1, A2 ], B ]
		Root = MakeAnimNode<FTestNode>(Context, 0, Trace);
		FUAFAnimNodePtr A = MakeAnimNode<FTestNode>(Context, 1, Trace);
		FUAFAnimNodePtr A1 = MakeAnimNode<FTestNode>(Context, 2, Trace);
		FUAFAnimNodePtr A2 = MakeAnimNode<FTestNode>(Context, 3, Trace);
		FUAFAnimNodePtr B = MakeAnimNode<FTestNode>(Context, 4, Trace);

		RootRaw = static_cast<FTestNode*>(Root.GetReference());
		ARaw = static_cast<FTestNode*>(A.GetReference());
		A1Raw = static_cast<FTestNode*>(A1.GetReference());
		A2Raw = static_cast<FTestNode*>(A2.GetReference());
		BRaw = static_cast<FTestNode*>(B.GetReference());

		ARaw->TestAddChild(A1);
		ARaw->TestAddChild(A2);
		RootRaw->TestAddChild(A);
		RootRaw->TestAddChild(B);
	}

	{
		FUAFAnimGraphUpdateContext Context(HostObject, VariablesOwner, GCReferences, 0.033f);

		// Drop a few PreAnimOps to exercise the "no PreAnimOp" path (line 276)
		A1Raw->TestClearPreAnimOp();
		BRaw->TestClearPreAnimOp();

		const TArray<FUAFAnimOp*> AnimOps = UpdateGraph(Context, *Root);

		// Expected ordering:
		//   Pre(Root), Pre(A),               (no Pre(A1)), Post(A1),
		//   Pre(A2), Post(A2), Post(A),
		//   (no Pre(B)), Post(B), Post(Root)
		const TArray<FUAFAnimOp*> Expected = {
			&RootRaw->PreOp,
			&ARaw->PreOp,
			&A1Raw->PostOp,
			&A2Raw->PreOp,
			&A2Raw->PostOp,
			&ARaw->PostOp,
			&BRaw->PostOp,
			&RootRaw->PostOp,
		};

		REQUIRE(AnimOps.Num() == Expected.Num());
		for (int32 OpIndex = 0; OpIndex < Expected.Num(); ++OpIndex)
		{
			CHECK_EQUAL(AnimOps[OpIndex], Expected[OpIndex]);
		}
	}

	// Graph destruction
	{
		FUAFAnimGraphUpdateContext Context(HostObject, VariablesOwner, GCReferences, 0.0f);
		Root = nullptr;
	}
}

TEST_CASE("UpdateGraph.InterfaceQuery", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;
	using namespace UE::UAF::UpdateGraphTests;

	UObject* HostObject = nullptr;
	FUAFAssetInstance* VariablesOwner = nullptr;
	FUAFAnimNodeReferenceCollector GCReferences;

	FNodeTrace Trace;
	FUAFAnimNodePtr Root;
	FUAFAnimNodePtr PlainChild;
	FUAFAnimNodePtr InterfaceImpl;

	// Construct our graph
	{
		FUAFAnimGraphUpdateContext Context(HostObject, VariablesOwner, GCReferences, 0.033f);

		// Build:  Root [ PlainChild, InterfaceImpl ]
		Root = MakeAnimNode<FTestNode>(Context, 0, Trace);
		PlainChild = MakeAnimNode<FTestNode>(Context, 1, Trace);
		InterfaceImpl = MakeAnimNode<FTestInterfaceNode>(Context, /*Tag=*/42);

		static_cast<FTestNode*>(Root.GetReference())->TestAddChild(PlainChild);
		static_cast<FTestNode*>(Root.GetReference())->TestAddChild(InterfaceImpl);
	}

	// Direct cast: only the implementing node returns a non-null interface
	ITestNodeInterface* DirectInterface = Cast<ITestNodeInterface>(InterfaceImpl.GetReference());
	REQUIRE(DirectInterface != nullptr);
	CHECK_EQUAL(DirectInterface->GetTag(), 42);

	ITestNodeInterface* PlainInterface = Cast<ITestNodeInterface>(PlainChild.GetReference());
	CHECK_EQUAL(PlainInterface, static_cast<ITestNodeInterface*>(nullptr));

	// Tree-walking search from the root should find the implementing descendant
	ITestNodeInterface* Found = Root->FindInterface<ITestNodeInterface>();
	CHECK_EQUAL(Found, DirectInterface);

	// Ensure the graph still updates cleanly with a node overriding GetInterface
	{
		FUAFAnimGraphUpdateContext Context(HostObject, VariablesOwner, GCReferences, 0.033f);
		UpdateGraph(Context, *Root);
		CHECK_EQUAL(Trace.Visits.Num(), 4);	// Root+PlainChild visit twice each; InterfaceImpl does not record
	}

	// Graph destruction
	{
		FUAFAnimGraphUpdateContext Context(HostObject, VariablesOwner, GCReferences, 0.0f);
		InterfaceImpl = nullptr;
		PlainChild = nullptr;
		Root = nullptr;
	}
}

// ---------------------------------------------------------------------------
// FUAFAnimGraphUpdateContext scoped type stack
//
// Most of the scoped-types behavior is exercised through nodes whose
// PreUpdate/PostUpdate hooks drive the stack. Observation of Find/ForEach
// results is captured into lambdas the test installs on the nodes.
// The last tests push and pop while a node builds its child, in its
// constructor or in its PreUpdate.
// ---------------------------------------------------------------------------

namespace UE::UAF::UpdateGraphTests
{
	// Primary scoped type used by the tests below
	struct IScopedTestTypeA
	{
		static constexpr FUAFScopedTypeId TypeId = FUAFScopedTypeId::MakeFromString(TEXT("UAFAnimNodeUpdateTests::IScopedTestTypeA"));

		// The tag the node was seeded with so tests can identify which
		// instance was found on the stack
		int32 Tag = 0;
	};

	// Secondary scoped type used to validate that Find/ForEach correctly
	// filter on TypeId rather than just returning the top entry
	struct IScopedTestTypeB
	{
		static constexpr FUAFScopedTypeId TypeId = FUAFScopedTypeId::MakeFromString(TEXT("UAFAnimNodeUpdateTests::IScopedTestTypeB"));

		int32 Tag = 0;
	};

	// A test node that uses IScopedTestTypeA and pushes/pops it
	// as a scoped type during its Pre/PostUpdate. A user-supplied lambda
	// observes the scope state after the push (in PreUpdate) and before the
	// pop (in PostUpdate).
	class FScopedPushNodeA : public FUAFAnimNode
	{
	public:
		FScopedPushNodeA(FUAFAnimGraphUpdateContext& Context, int32 InTag)
			: FUAFAnimNode(Context)
			, PostOp()
		{
			InitializeAs<FScopedPushNodeA>(Context);
			SetPostAnimOp(&PostOp);

			TypeA.Tag = InTag;
		}

		void TestAddChild(const FUAFAnimNodePtr& Child)
		{
			AddChild(Child);
			PostOp = Tests::FUAFDummyPostAnimOp(GetNumChildren());
		}

		TFunction<void(FUAFAnimGraphUpdateContext&)> PreObserver;
		TFunction<void(FUAFAnimGraphUpdateContext&)> PostObserver;

		Tests::FUAFDummyPostAnimOp PostOp;
		IScopedTestTypeA TypeA;

	protected:
		virtual void PreUpdate(FUAFAnimGraphUpdateContext& Context) override
		{
			Context.PushScoped(&TypeA);

			if (PreObserver)
			{
				PreObserver(Context);
			}
		}

		virtual void PostUpdate(FUAFAnimGraphUpdateContext& Context) override
		{
			if (PostObserver)
			{
				PostObserver(Context);
			}

			Context.PopScoped(&TypeA);
		}
	};

	// Same shape as FScopedPushNodeA but for IScopedTestTypeB so we can
	// stack two different type ids on the same Pre/PostUpdate axis.
	class FScopedPushNodeB : public FUAFAnimNode
	{
	public:
		FScopedPushNodeB(FUAFAnimGraphUpdateContext& Context, int32 InTag)
			: FUAFAnimNode(Context)
			, PostOp()
		{
			InitializeAs<FScopedPushNodeB>(Context);
			SetPostAnimOp(&PostOp);

			TypeB.Tag = InTag;
		}

		void TestAddChild(const FUAFAnimNodePtr& Child)
		{
			AddChild(Child);
			PostOp = Tests::FUAFDummyPostAnimOp(GetNumChildren());
		}

		Tests::FUAFDummyPostAnimOp PostOp;
		IScopedTestTypeB TypeB;

	protected:
		virtual void PreUpdate(FUAFAnimGraphUpdateContext& Context) override
		{
			Context.PushScoped(&TypeB);
		}

		virtual void PostUpdate(FUAFAnimGraphUpdateContext& Context) override
		{
			Context.PopScoped(&TypeB);
		}
	};

	// A leaf node that runs a user-supplied lambda during its PreUpdate. This
	// is the test's window into the scope state from somewhere deeper than the
	// pushing node, exercising the "child observes parent's scope" pattern.
	class FObserverNode : public FUAFAnimNode
	{
	public:
		FObserverNode(FUAFAnimGraphUpdateContext& Context)
			: FUAFAnimNode(Context)
			, PostOp()
		{
			InitializeAs<FObserverNode>(Context);
			SetPostAnimOp(&PostOp);
		}

		TFunction<void(FUAFAnimGraphUpdateContext&)> PreObserver;

		Tests::FUAFDummyPostAnimOp PostOp;

	protected:
		virtual void PreUpdate(FUAFAnimGraphUpdateContext& Context) override
		{
			if (PreObserver)
			{
				PreObserver(Context);
			}
		}
	};

	// A leaf node that records the IScopedTestTypeA it reads in its constructor
	class FConstructionObserverNode : public FUAFAnimNode
	{
	public:
		FConstructionObserverNode(FUAFAnimGraphUpdateContext& Context, IScopedTestTypeA** OutSeen)
			: FUAFAnimNode(Context)
			, PostOp()
		{
			InitializeAs<FConstructionObserverNode>(Context);
			SetPostAnimOp(&PostOp);

			*OutSeen = Context.FindScoped<IScopedTestTypeA>();
		}

		Tests::FUAFDummyPostAnimOp PostOp;
	};

	// A node that pushes IScopedTestTypeA only while it builds its child, in its constructor or in its first
	// PreUpdate. It records what its child reads, and what it reads itself after the pop.
	class FBuildScopeNodeA : public FUAFAnimNode
	{
	public:
		FBuildScopeNodeA(FUAFAnimGraphUpdateContext& Context, int32 InTag, bool bBuildInConstructor)
			: FUAFAnimNode(Context)
			, PostOp()
		{
			InitializeAs<FBuildScopeNodeA>(Context);
			SetPostAnimOp(&PostOp);

			TypeA.Tag = InTag;

			if (bBuildInConstructor)
			{
				BuildChild(Context);
			}
		}

		Tests::FUAFDummyPostAnimOp PostOp;
		IScopedTestTypeA TypeA;

		// What our child read in its constructor
		IScopedTestTypeA* SeenByChild = nullptr;

		// What we read after our pop
		IScopedTestTypeA* SeenAfterBuild = nullptr;

	protected:
		virtual void PreUpdate(FUAFAnimGraphUpdateContext& Context) override
		{
			if (!HasChildren())
			{
				BuildChild(Context);
			}
		}

	private:
		void BuildChild(FUAFAnimGraphUpdateContext& Context)
		{
			{
				TUAFScopedTypeGuard TypeAGuard(Context, &TypeA);
				AddChild(MakeAnimNode<FConstructionObserverNode>(Context, &SeenByChild));
			}

			SeenAfterBuild = Context.FindScoped<IScopedTestTypeA>();
			PostOp = Tests::FUAFDummyPostAnimOp(GetNumChildren());
		}
	};
}

TEST_CASE("FUAFAnimGraphUpdateContext.PushAndPopScoped_RoundTrip", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;
	using namespace UE::UAF::UpdateGraphTests;

	UObject* HostObject = nullptr;
	FUAFAssetInstance* VariablesOwner = nullptr;
	FUAFAnimNodeReferenceCollector GCReferences;

	FUAFAnimNodePtr Root;

	// A single pusher with a plain leaf observer. The pusher runs Push during
	// its PreUpdate and Pop during its PostUpdate. The observer simply confirms
	// the scope is visible from a child by capturing the pointer returned by
	// FindScoped; the actual assertions are made on captured state
	// after UpdateGraph returns so failures show up at the TEST_CASE level.
	IScopedTestTypeA* SeenDuringPusherPreUpdate = nullptr;
	IScopedTestTypeA* SeenDuringPusherPostUpdate = nullptr;
	IScopedTestTypeA* SeenDuringChildPreUpdate = nullptr;
	FScopedPushNodeA* PusherNodeRaw = nullptr;

	{
		FUAFAnimGraphUpdateContext Context(HostObject, VariablesOwner, GCReferences, 0.033f);

		Root = MakeAnimNode<FScopedPushNodeA>(Context, /*Tag=*/7);
		FUAFAnimNodePtr Observer = MakeAnimNode<FObserverNode>(Context);

		PusherNodeRaw = static_cast<FScopedPushNodeA*>(Root.GetReference());
		FObserverNode* ObserverRaw = static_cast<FObserverNode*>(Observer.GetReference());

		PusherNodeRaw->PreObserver = [&SeenDuringPusherPreUpdate](FUAFAnimGraphUpdateContext& Ctx)
		{
			SeenDuringPusherPreUpdate = Ctx.FindScoped<IScopedTestTypeA>();
		};
		PusherNodeRaw->PostObserver = [&SeenDuringPusherPostUpdate](FUAFAnimGraphUpdateContext& Ctx)
		{
			// The scope is still active here (Pop happens after the observer runs)
			SeenDuringPusherPostUpdate = Ctx.FindScoped<IScopedTestTypeA>();
		};
		ObserverRaw->PreObserver = [&SeenDuringChildPreUpdate](FUAFAnimGraphUpdateContext& Ctx)
		{
			SeenDuringChildPreUpdate = Ctx.FindScoped<IScopedTestTypeA>();
		};

		PusherNodeRaw->TestAddChild(Observer);
	}

	{
		FUAFAnimGraphUpdateContext Context(HostObject, VariablesOwner, GCReferences, 0.033f);
		UpdateGraph(Context, *Root);
	}

	// The pushed type should be visible both inside the pusher's own
	// Pre/PostUpdate and from the observer node nested beneath it.
	CHECK_EQUAL(SeenDuringPusherPreUpdate, &PusherNodeRaw->TypeA);
	CHECK_EQUAL(SeenDuringPusherPostUpdate, &PusherNodeRaw->TypeA);
	CHECK_EQUAL(SeenDuringChildPreUpdate, &PusherNodeRaw->TypeA);

	// After the traversal completes Push/Pop should have balanced and the
	// stack should hold no entry of this scoped type anymore.
	{
		FUAFAnimGraphUpdateContext Context(HostObject, VariablesOwner, GCReferences, 0.033f);
		CHECK_EQUAL(Context.FindScoped<IScopedTestTypeA>(), static_cast<IScopedTestTypeA*>(nullptr));
	}

	// Graph destruction
	{
		FUAFAnimGraphUpdateContext Context(HostObject, VariablesOwner, GCReferences, 0.0f);
		Root = nullptr;
	}
}

TEST_CASE("FUAFAnimGraphUpdateContext.FindScoped_ReturnsTopMostOfMatchingType", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;
	using namespace UE::UAF::UpdateGraphTests;

	UObject* HostObject = nullptr;
	FUAFAssetInstance* VariablesOwner = nullptr;
	FUAFAnimNodeReferenceCollector GCReferences;

	// Outer pushes Tag=1, Inner pushes Tag=2 (same interface). From the leaf
	// observer beneath Inner we expect to see Inner (the most recent push).
	// After Inner pops on the way back up, the outer observer (Outer's
	// PostObserver) should see Outer again, proving the previous entry was
	// restored rather than lost.
	FUAFAnimNodePtr Root;
	IScopedTestTypeA* SeenFromLeaf = nullptr;
	IScopedTestTypeA* SeenFromOuterPost = nullptr;
	FScopedPushNodeA* OuterRaw = nullptr;
	FScopedPushNodeA* InnerRaw = nullptr;

	{
		FUAFAnimGraphUpdateContext Context(HostObject, VariablesOwner, GCReferences, 0.033f);

		Root = MakeAnimNode<FScopedPushNodeA>(Context, /*Tag=*/1);
		FUAFAnimNodePtr Inner = MakeAnimNode<FScopedPushNodeA>(Context, /*Tag=*/2);
		FUAFAnimNodePtr Leaf = MakeAnimNode<FObserverNode>(Context);

		OuterRaw = static_cast<FScopedPushNodeA*>(Root.GetReference());
		InnerRaw = static_cast<FScopedPushNodeA*>(Inner.GetReference());
		FObserverNode* LeafRaw = static_cast<FObserverNode*>(Leaf.GetReference());

		LeafRaw->PreObserver = [&SeenFromLeaf](FUAFAnimGraphUpdateContext& Ctx)
		{
			SeenFromLeaf = Ctx.FindScoped<IScopedTestTypeA>();
		};
		OuterRaw->PostObserver = [&SeenFromOuterPost](FUAFAnimGraphUpdateContext& Ctx)
		{
			SeenFromOuterPost = Ctx.FindScoped<IScopedTestTypeA>();
		};

		InnerRaw->TestAddChild(Leaf);
		OuterRaw->TestAddChild(Inner);
	}

	{
		FUAFAnimGraphUpdateContext Context(HostObject, VariablesOwner, GCReferences, 0.033f);
		UpdateGraph(Context, *Root);
	}

	CHECK_EQUAL(SeenFromLeaf, &InnerRaw->TypeA);
	CHECK_EQUAL(SeenFromOuterPost, &OuterRaw->TypeA);

	// Graph destruction
	{
		FUAFAnimGraphUpdateContext Context(HostObject, VariablesOwner, GCReferences, 0.0f);
		Root = nullptr;
	}
}

TEST_CASE("FUAFAnimGraphUpdateContext.FindScoped_SkipsNonMatchingTypeIds", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;
	using namespace UE::UAF::UpdateGraphTests;

	UObject* HostObject = nullptr;
	FUAFAssetInstance* VariablesOwner = nullptr;
	FUAFAnimNodeReferenceCollector GCReferences;

	// Outer pushes IScopedTestTypeA, Inner pushes IScopedTestTypeB.
	// A Find from the leaf for InterfaceA must walk past the top entry
	// (InterfaceB) and return Outer's pointer. A Find for InterfaceB must
	// return Inner. A Find for an interface that was never pushed must
	// return nullptr.
	FUAFAnimNodePtr Root;
	IScopedTestTypeA* SeenA = nullptr;
	IScopedTestTypeB* SeenB = nullptr;
	IScopedTestTypeA* SeenAWhenNonePresent = nullptr;
	FScopedPushNodeA* OuterRaw = nullptr;
	FScopedPushNodeB* InnerRaw = nullptr;

	{
		FUAFAnimGraphUpdateContext Context(HostObject, VariablesOwner, GCReferences, 0.033f);

		// Before anything is pushed Find should return nullptr (sentinel-only stack)
		SeenAWhenNonePresent = Context.FindScoped<IScopedTestTypeA>();

		Root = MakeAnimNode<FScopedPushNodeA>(Context, /*Tag=*/10);
		FUAFAnimNodePtr Inner = MakeAnimNode<FScopedPushNodeB>(Context, /*Tag=*/20);
		FUAFAnimNodePtr Leaf = MakeAnimNode<FObserverNode>(Context);

		OuterRaw = static_cast<FScopedPushNodeA*>(Root.GetReference());
		InnerRaw = static_cast<FScopedPushNodeB*>(Inner.GetReference());
		FObserverNode* LeafRaw = static_cast<FObserverNode*>(Leaf.GetReference());

		LeafRaw->PreObserver = [&SeenA, &SeenB](FUAFAnimGraphUpdateContext& Ctx)
		{
			SeenA = Ctx.FindScoped<IScopedTestTypeA>();
			SeenB = Ctx.FindScoped<IScopedTestTypeB>();
		};

		InnerRaw->TestAddChild(Leaf);
		OuterRaw->TestAddChild(Inner);
	}

	{
		FUAFAnimGraphUpdateContext Context(HostObject, VariablesOwner, GCReferences, 0.033f);
		UpdateGraph(Context, *Root);
	}

	CHECK_EQUAL(SeenAWhenNonePresent, nullptr);
	CHECK_EQUAL(SeenA, &OuterRaw->TypeA);
	CHECK_EQUAL(SeenB, &InnerRaw->TypeB);

	// Graph destruction
	{
		FUAFAnimGraphUpdateContext Context(HostObject, VariablesOwner, GCReferences, 0.0f);
		Root = nullptr;
	}
}

TEST_CASE("FUAFAnimGraphUpdateContext.ForEachScoped_VisitsAllMatchingFromTopDown", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;
	using namespace UE::UAF::UpdateGraphTests;

	UObject* HostObject = nullptr;
	FUAFAssetInstance* VariablesOwner = nullptr;
	FUAFAnimNodeReferenceCollector GCReferences;

	// Build Outer (Tag=1) -> Inner (Tag=2) -> Leaf. From the leaf, ForEach
	// over IScopedTestTypeA must visit Inner first (top of stack) then
	// Outer, in that order. Returning Continue from every callback should
	// result in both being visited exactly once.
	FUAFAnimNodePtr Root;
	TArray<int32> VisitedTagsContinue;
	TArray<int32> VisitedTagsStop;
	int32 VisitedCountNoMatches = 0;

	{
		FUAFAnimGraphUpdateContext Context(HostObject, VariablesOwner, GCReferences, 0.033f);

		// Empty/sentinel stack: ForEach should never call the lambda
		Context.ForEachScoped<IScopedTestTypeA>(
			[&VisitedCountNoMatches](IScopedTestTypeA*) -> EUAFIterationResult
			{
				++VisitedCountNoMatches;
				return EUAFIterationResult::Continue;
			});

		Root = MakeAnimNode<FScopedPushNodeA>(Context, /*Tag=*/1);
		FUAFAnimNodePtr Inner = MakeAnimNode<FScopedPushNodeA>(Context, /*Tag=*/2);
		FUAFAnimNodePtr Leaf = MakeAnimNode<FObserverNode>(Context);

		FScopedPushNodeA* OuterRaw = static_cast<FScopedPushNodeA*>(Root.GetReference());
		FScopedPushNodeA* InnerRaw = static_cast<FScopedPushNodeA*>(Inner.GetReference());
		FObserverNode* LeafRaw = static_cast<FObserverNode*>(Leaf.GetReference());

		LeafRaw->PreObserver = [&VisitedTagsContinue, &VisitedTagsStop](FUAFAnimGraphUpdateContext& Ctx)
		{
			Ctx.ForEachScoped<IScopedTestTypeA>(
				[&VisitedTagsContinue](IScopedTestTypeA* ScopedData) -> EUAFIterationResult
				{
					VisitedTagsContinue.Add(ScopedData->Tag);
					return EUAFIterationResult::Continue;
				});

			Ctx.ForEachScoped<IScopedTestTypeA>(
				[&VisitedTagsStop](IScopedTestTypeA* ScopedData) -> EUAFIterationResult
				{
					VisitedTagsStop.Add(ScopedData->Tag);
					return EUAFIterationResult::Stop;
				});
		};

		InnerRaw->TestAddChild(Leaf);
		OuterRaw->TestAddChild(Inner);
	}

	{
		FUAFAnimGraphUpdateContext Context(HostObject, VariablesOwner, GCReferences, 0.033f);
		UpdateGraph(Context, *Root);
	}

	// No matching entries on the stack -> the callback must not run
	CHECK_EQUAL(VisitedCountNoMatches, 0);

	// Continue: every matching entry visited from top (Inner=2) down (Outer=1)
	REQUIRE(VisitedTagsContinue.Num() == 2);
	CHECK_EQUAL(VisitedTagsContinue[0], 2);
	CHECK_EQUAL(VisitedTagsContinue[1], 1);

	// Stop: only the first matching entry is visited
	REQUIRE(VisitedTagsStop.Num() == 1);
	CHECK_EQUAL(VisitedTagsStop[0], 2);

	// Graph destruction
	{
		FUAFAnimGraphUpdateContext Context(HostObject, VariablesOwner, GCReferences, 0.0f);
		Root = nullptr;
	}
}

TEST_CASE("FUAFAnimGraphUpdateContext.PushAndPopScoped_OutsideTraversal", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;
	using namespace UE::UAF::UpdateGraphTests;

	UObject* HostObject = nullptr;
	FUAFAssetInstance* VariablesOwner = nullptr;
	FUAFAnimNodeReferenceCollector GCReferences;

	FUAFAnimGraphUpdateContext Context(HostObject, VariablesOwner, GCReferences, 0.033f);

	// The context owner pushes with no active node
	IScopedTestTypeA TypeA;
	Context.PushScoped(&TypeA);
	CHECK_EQUAL(Context.FindScoped<IScopedTestTypeA>(), &TypeA);

	Context.PopScoped(&TypeA);
	CHECK_EQUAL(Context.FindScoped<IScopedTestTypeA>(), static_cast<IScopedTestTypeA*>(nullptr));

	// The guard pushes for its lifetime, and restores the entry below it
	IScopedTestTypeA OuterTypeA;
	Context.PushScoped(&OuterTypeA);
	{
		TUAFScopedTypeGuard TypeAGuard(Context, &TypeA);
		CHECK_EQUAL(Context.FindScoped<IScopedTestTypeA>(), &TypeA);
	}
	CHECK_EQUAL(Context.FindScoped<IScopedTestTypeA>(), &OuterTypeA);

	Context.PopScoped(&OuterTypeA);
	CHECK_EQUAL(Context.FindScoped<IScopedTestTypeA>(), static_cast<IScopedTestTypeA*>(nullptr));
}

TEST_CASE("FUAFAnimGraphUpdateContext.PushAndPopScoped_DuringConstruction", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;
	using namespace UE::UAF::UpdateGraphTests;

	UObject* HostObject = nullptr;
	FUAFAssetInstance* VariablesOwner = nullptr;
	FUAFAnimNodeReferenceCollector GCReferences;

	FUAFAnimNodePtr Root;

	// Built outside of the traversal, so the push has no active node
	{
		FUAFAnimGraphUpdateContext Context(HostObject, VariablesOwner, GCReferences, 0.033f);
		Root = MakeAnimNode<FBuildScopeNodeA>(Context, /*Tag=*/3, /*bBuildInConstructor=*/true);
	}

	FBuildScopeNodeA* RootRaw = static_cast<FBuildScopeNodeA*>(Root.GetReference());

	// The child reads the scope during its construction, and the scope is gone after the build
	CHECK_EQUAL(RootRaw->SeenByChild, &RootRaw->TypeA);
	CHECK_EQUAL(RootRaw->SeenAfterBuild, static_cast<IScopedTestTypeA*>(nullptr));

	// The update traversal still works after a push during construction
	{
		FUAFAnimGraphUpdateContext Context(HostObject, VariablesOwner, GCReferences, 0.033f);
		UpdateGraph(Context, *Root);
	}

	// Graph destruction
	{
		FUAFAnimGraphUpdateContext Context(HostObject, VariablesOwner, GCReferences, 0.0f);
		Root = nullptr;
	}
}

TEST_CASE("FUAFAnimGraphUpdateContext.PushAndPopScoped_DuringConstructionInParentPreUpdate", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;
	using namespace UE::UAF::UpdateGraphTests;

	UObject* HostObject = nullptr;
	FUAFAssetInstance* VariablesOwner = nullptr;
	FUAFAnimNodeReferenceCollector GCReferences;

	// The outer node pushes Tag=1 in its PreUpdate, then constructs a node that pushes Tag=2 while it builds its
	// child. The push and the pop of that construction happen on behalf of the outer node, during its PreUpdate.
	FUAFAnimNodePtr Root;
	FUAFAnimNodePtr Built;
	FScopedPushNodeA* OuterRaw = nullptr;

	{
		FUAFAnimGraphUpdateContext Context(HostObject, VariablesOwner, GCReferences, 0.033f);

		Root = MakeAnimNode<FScopedPushNodeA>(Context, /*Tag=*/1);
		OuterRaw = static_cast<FScopedPushNodeA*>(Root.GetReference());

		OuterRaw->PreObserver = [&Built](FUAFAnimGraphUpdateContext& Ctx)
		{
			Built = MakeAnimNode<FBuildScopeNodeA>(Ctx, /*Tag=*/2, /*bBuildInConstructor=*/true);
		};
	}

	{
		FUAFAnimGraphUpdateContext Context(HostObject, VariablesOwner, GCReferences, 0.033f);
		UpdateGraph(Context, *Root);
	}

	REQUIRE(Built.IsValid());
	FBuildScopeNodeA* BuiltRaw = static_cast<FBuildScopeNodeA*>(Built.GetReference());

	// The child reads the innermost scope, and the pop restores the scope of the outer node
	CHECK_EQUAL(BuiltRaw->SeenByChild, &BuiltRaw->TypeA);
	CHECK_EQUAL(BuiltRaw->SeenAfterBuild, &OuterRaw->TypeA);

	// Graph destruction
	{
		FUAFAnimGraphUpdateContext Context(HostObject, VariablesOwner, GCReferences, 0.0f);
		Built = nullptr;
		Root = nullptr;
	}
}

TEST_CASE("FUAFAnimGraphUpdateContext.PushAndPopScoped_DuringPreUpdate", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;
	using namespace UE::UAF::UpdateGraphTests;

	UObject* HostObject = nullptr;
	FUAFAssetInstance* VariablesOwner = nullptr;
	FUAFAnimNodeReferenceCollector GCReferences;

	// The outer node pushes Tag=1. Its child pushes Tag=2 and pops it in its own PreUpdate, while it builds its child.
	FUAFAnimNodePtr Root;
	FScopedPushNodeA* OuterRaw = nullptr;
	FBuildScopeNodeA* InnerRaw = nullptr;
	IScopedTestTypeA* SeenFromOuterPost = nullptr;

	{
		FUAFAnimGraphUpdateContext Context(HostObject, VariablesOwner, GCReferences, 0.033f);

		Root = MakeAnimNode<FScopedPushNodeA>(Context, /*Tag=*/1);
		FUAFAnimNodePtr Inner = MakeAnimNode<FBuildScopeNodeA>(Context, /*Tag=*/2, /*bBuildInConstructor=*/false);

		OuterRaw = static_cast<FScopedPushNodeA*>(Root.GetReference());
		InnerRaw = static_cast<FBuildScopeNodeA*>(Inner.GetReference());

		OuterRaw->PostObserver = [&SeenFromOuterPost](FUAFAnimGraphUpdateContext& Ctx)
		{
			SeenFromOuterPost = Ctx.FindScoped<IScopedTestTypeA>();
		};

		OuterRaw->TestAddChild(Inner);
	}

	CHECK_FALSE(InnerRaw->HasChildren());

	{
		FUAFAnimGraphUpdateContext Context(HostObject, VariablesOwner, GCReferences, 0.033f);
		UpdateGraph(Context, *Root);
	}

	REQUIRE(InnerRaw->HasChildren());
	CHECK_EQUAL(InnerRaw->SeenByChild, &InnerRaw->TypeA);
	CHECK_EQUAL(InnerRaw->SeenAfterBuild, &OuterRaw->TypeA);

	// The pop in PreUpdate left the entry of the outer node in place
	CHECK_EQUAL(SeenFromOuterPost, &OuterRaw->TypeA);

	// Graph destruction
	{
		FUAFAnimGraphUpdateContext Context(HostObject, VariablesOwner, GCReferences, 0.0f);
		Root = nullptr;
	}
}

// ---------------------------------------------------------------------------
// FUAFAnimGraphUpdateContext::PushAbsoluteWeight
// ---------------------------------------------------------------------------

namespace UE::UAF::TotalWeightTests
{
	// What a node saw during its PreUpdate
	struct FTotalWeightVisit
	{
		int32 NodeId = 0;
		float TotalWeight = 0.0f;
	};

	struct FTotalWeightTrace
	{
		TArray<FTotalWeightVisit> Visits;

		[[nodiscard]] const FTotalWeightVisit* FindVisit(int32 NodeId) const
		{
			return Visits.FindByPredicate([NodeId](const FTotalWeightVisit& Visit) { return Visit.NodeId == NodeId; });
		}
	};

	// A node that can push a total weight around its children, and that records the total weight it reads after
	// its own push
	class FTotalWeightTestNode : public FUAFAnimNode
	{
	public:
		FTotalWeightTestNode(FUAFAnimGraphUpdateContext& Context, int32 InNodeId, FTotalWeightTrace& InTrace)
			: FUAFAnimNode(Context)
			, NodeId(InNodeId)
			, Trace(&InTrace)
		{
			InitializeAs<FTotalWeightTestNode>(Context);

			SetPostAnimOp(&PostOp);
		}

		// Adds a child with an edge weight. The PostAnimOp consumes every child
		void TestAddChild(const FUAFAnimNodePtr& Child, float InChildWeight = 1.0f)
		{
			AddChild(Child);
			ChildWeights.Add(InChildWeight);

			PostOp = Tests::FUAFDummyPostAnimOp(GetNumChildren());
		}

		virtual float GetChildBlendWeight(int32 ChildIndex) const override
		{
			return ChildWeights.IsValidIndex(ChildIndex) ? ChildWeights[ChildIndex] : 1.0f;
		}

		Tests::FUAFDummyPostAnimOp PostOp;

		// Pushed in PreUpdate and popped in PostUpdate when set
		TOptional<float> TotalWeightToPush;

	protected:
		virtual void PreUpdate(FUAFAnimGraphUpdateContext& Context) override
		{
			if (TotalWeightToPush.IsSet())
			{
				Context.PushAbsoluteWeight(*TotalWeightToPush);
			}

			Trace->Visits.Add({ NodeId, Context.GetTotalWeight() });
		}

		virtual void PostUpdate(FUAFAnimGraphUpdateContext& Context) override
		{
			if (TotalWeightToPush.IsSet())
			{
				Context.PopWeight();
			}
		}

	private:
		TArray<float> ChildWeights;
		int32 NodeId = 0;
		FTotalWeightTrace* Trace = nullptr;
	};
}

TEST_CASE("UpdateContext.AbsoluteWeightReplacesAndRestoresTheTotal", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;
	using namespace UE::UAF::TotalWeightTests;

	// Root [ Pusher(0.25) [ Inner [ Leaf ] ], Sibling ] with edge weights 0.5 and 0.5
	// The push replaces the 0.5 of the edge. The pop restores it for the rest of the walk
	FUAFAnimNodeReferenceCollector GCReferences;
	FTotalWeightTrace Trace;
	FUAFAnimNodePtr Root;

	{
		FUAFAnimGraphUpdateContext Context(nullptr, nullptr, GCReferences, 0.0f);

		FUAFAnimNodePtr PusherPtr, InnerPtr, LeafPtr, SiblingPtr;
		Root = MakeAnimNode<FTotalWeightTestNode>(Context, 0, Trace);
		PusherPtr = MakeAnimNode<FTotalWeightTestNode>(Context, 1, Trace);
		InnerPtr = MakeAnimNode<FTotalWeightTestNode>(Context, 2, Trace);
		LeafPtr = MakeAnimNode<FTotalWeightTestNode>(Context, 3, Trace);
		SiblingPtr = MakeAnimNode<FTotalWeightTestNode>(Context, 4, Trace);

		FTotalWeightTestNode* Pusher = static_cast<FTotalWeightTestNode*>(PusherPtr.GetReference());
		Pusher->TotalWeightToPush = 0.25f;

		static_cast<FTotalWeightTestNode*>(InnerPtr.GetReference())->TestAddChild(LeafPtr);
		Pusher->TestAddChild(InnerPtr);
		static_cast<FTotalWeightTestNode*>(Root.GetReference())->TestAddChild(PusherPtr, 0.5f);
		static_cast<FTotalWeightTestNode*>(Root.GetReference())->TestAddChild(SiblingPtr, 0.5f);
	}

	auto Update = [&GCReferences, &Trace, &Root]()
	{
		Trace = FTotalWeightTrace();

		FUAFAnimGraphUpdateContext Context(nullptr, nullptr, GCReferences, 0.033f);
		UpdateGraph(Context, *Root);
	};

	Update();

	const FTotalWeightVisit* PusherVisit = Trace.FindVisit(1);
	const FTotalWeightVisit* InnerVisit = Trace.FindVisit(2);
	const FTotalWeightVisit* LeafVisit = Trace.FindVisit(3);
	const FTotalWeightVisit* SiblingVisit = Trace.FindVisit(4);
	REQUIRE(PusherVisit != nullptr);
	REQUIRE(InnerVisit != nullptr);
	REQUIRE(LeafVisit != nullptr);
	REQUIRE(SiblingVisit != nullptr);

	// The value replaces the total, it does not multiply it
	CHECK_EQUAL(PusherVisit->TotalWeight, 0.25f);
	CHECK_EQUAL(InnerVisit->TotalWeight, 0.25f);
	CHECK_EQUAL(LeafVisit->TotalWeight, 0.25f);

	// The sibling reads its own edge weight from the restored parent total
	CHECK_EQUAL(SiblingVisit->TotalWeight, 0.5f);

	// A second update must see the same values, which proves that the stack is balanced
	Update();
	REQUIRE(Trace.FindVisit(4) != nullptr);
	CHECK_EQUAL(Trace.FindVisit(4)->TotalWeight, 0.5f);

	// Graph destruction
	{
		FUAFAnimGraphUpdateContext Context(nullptr, nullptr, GCReferences, 0.0f);
		Root = nullptr;
	}
}
