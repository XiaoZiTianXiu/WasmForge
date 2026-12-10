// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "CoreMinimal.h"
#include "TestHarness.h"

#include "UAFAnimNodeTests.h"
#include "UAF/AnimNodeCore/UAFAnimNode.h"
#include "UAF/AnimNodeCore/UAFAnimNodeInterfaceId.h"
#include "UAF/AnimNodeCore/UAFAnimNodeReferenceCollector.h"
#include "UAF/AnimNodeCore/UAFAnimNodeUpdate.h"
#include "UAF/AnimOpCore/UAFAnimOp.h"

#include <catch2/catch_test_macros.hpp>

// ---------------------------------------------------------------------------
// Test fixtures
//
// FUAFAnimNode keeps AddChild/RemoveChild/SetChildAt/ReplaceChildren/ResetChildren
// protected, so all coverage is funnelled through a local subclass that exposes the
// protected mutators via Test* thunks. The node also optionally implements a
// small test interface (via GetInterface override) and optionally tags itself
// as a modifier so we can validate EUAFAnimNodeSearchMode::StopAtNonModifier.
// ---------------------------------------------------------------------------

namespace UE::UAF::AnimNodeTests
{
	// Lightweight test interface used to validate FindInterface / Cast / CastChecked
	struct ITestNodeInterface
	{
		static constexpr FUAFAnimNodeInterfaceId InterfaceId = FUAFAnimNodeInterfaceId::MakeFromString(TEXT("UAFAnimNodeTests::ITestNodeInterface"));

		virtual ~ITestNodeInterface() = default;

		// Returns the tag value the test seeded into the implementing node
		virtual int32 GetTag() const = 0;
	};

#if DO_CHECK
	// Snapshot of the debug update predicates as observed inside a single Pre/PostUpdate visit
	struct FUpdateStateSample
	{
		const TCHAR* Phase = nullptr;	// TEXT("Pre") or TEXT("Post")
		bool bHasPreUpdated = false;
		bool bHasPostUpdated = false;
		bool bHasUpdatedOnce = false;
		bool bIsPreUpdating = false;
		bool bIsPostUpdating = false;
	};
#endif

	// Test fixture node. Exposes the protected child mutators via Test* thunks,
	// can optionally implement ITestNodeInterface, and can be tagged as a modifier.
	class FTestNode : public FUAFAnimNode, public ITestNodeInterface
	{
	public:
		FTestNode(FUAFAnimGraphUpdateContext& Context, int32 InTag = 0, bool bInImplementsInterface = false, bool bInIsModifier = false)
			: FUAFAnimNode(Context)
			, PostOp()
			, Tag(InTag)
			, bImplementsInterface(bInImplementsInterface)
		{
			InitializeAs<FTestNode>(Context);

			// Leaf nodes must have a PostAnimOp; setting one is harmless for non-leaves.
			SetPostAnimOp(&PostOp);

			if (bInIsModifier)
			{
				SetIsModifier(true);
			}
		}

		// Test-only thunks for the protected children API
		int32 TestAddChild(const FUAFAnimNodePtr& Child)
		{
			const int32 ChildIndex = AddChild(Child);

			// Our PostOp consumes every children we have
			PostOp = Tests::FUAFDummyPostAnimOp(GetNumChildren());

			return ChildIndex;
		}

		bool TestRemoveChild(const FUAFAnimNodePtr& Child)
		{
			return RemoveChild(Child);
		}

		void TestRemoveChildAt(int32 ChildIndex)
		{
			RemoveChildAt(ChildIndex);
		}

		void TestSetChildAt(int32 ChildIndex, const FUAFAnimNodePtr& Child)
		{
			SetChildAt(ChildIndex, Child);
		}

		bool TestReplaceChildren(TConstArrayView<FUAFAnimNodePtr> NewChildren)
		{
			const bool bTopologyChanged = ReplaceChildren(NewChildren);

			// Our PostOp consumes every children we have
			PostOp = Tests::FUAFDummyPostAnimOp(GetNumChildren());

			return bTopologyChanged;
		}

		void TestResetChildren()
		{
			ResetChildren();
		}

		virtual void* GetInterface(FUAFAnimNodeInterfaceId Id, FUAFAnimNodeVisitorStack& VisitorStack) override
		{
			if (bImplementsInterface && Id == ITestNodeInterface::InterfaceId)
			{
				return static_cast<ITestNodeInterface*>(this);
			}
			return FUAFAnimNode::GetInterface(Id, VisitorStack);
		}

		virtual int32 GetTag() const override
		{
			return Tag;
		}

#if DO_CHECK
		// Optional sink that, when set, receives a snapshot of the debug update
		// predicates from inside the node's PreUpdate and PostUpdate calls.
		TArray<FUpdateStateSample>* StateSink = nullptr;
#endif

	protected:
#if DO_CHECK
		virtual void PreUpdate(FUAFAnimGraphUpdateContext& Context) override
		{
			if (StateSink != nullptr)
			{
				StateSink->Add({
					TEXT("Pre"),
					HasPreUpdated(),
					HasPostUpdated(),
					HasUpdatedOnce(),
					IsPreUpdating(),
					IsPostUpdating()
				});
			}
		}

		virtual void PostUpdate(FUAFAnimGraphUpdateContext& Context) override
		{
			if (StateSink != nullptr)
			{
				StateSink->Add({
					TEXT("Post"),
					HasPreUpdated(),
					HasPostUpdated(),
					HasUpdatedOnce(),
					IsPreUpdating(),
					IsPostUpdating()
				});
			}
		}
#endif

	private:
		Tests::FUAFDummyPostAnimOp PostOp;
		int32 Tag = 0;
		bool bImplementsInterface = false;
	};
}

// ---------------------------------------------------------------------------
// Children management
// ---------------------------------------------------------------------------

TEST_CASE("FUAFAnimNode.AddChild", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;
	using namespace UE::UAF::AnimNodeTests;

	UObject* HostObject = nullptr;
	FUAFAssetInstance* VariablesOwner = nullptr;
	FUAFAnimNodeReferenceCollector GCReferences;

	FUAFAnimNodePtr Root;
	FUAFAnimNodePtr ChildA;
	FUAFAnimNodePtr ChildB;

	{
		FUAFAnimGraphUpdateContext Context(HostObject, VariablesOwner, GCReferences, 0.033f);

		Root = MakeAnimNode<FTestNode>(Context);
		ChildA = MakeAnimNode<FTestNode>(Context);
		ChildB = MakeAnimNode<FTestNode>(Context);

		FTestNode* RootRaw = static_cast<FTestNode*>(Root.GetReference());

		CHECK_FALSE(Root->HasChildren());
		CHECK_EQUAL(Root->GetNumChildren(), 0);

		const int32 IndexA = RootRaw->TestAddChild(ChildA);
		const int32 IndexB = RootRaw->TestAddChild(ChildB);

		CHECK_EQUAL(IndexA, 0);
		CHECK_EQUAL(IndexB, 1);
		CHECK(Root->HasChildren());
		CHECK_EQUAL(Root->GetNumChildren(), 2);
		CHECK_EQUAL(Root->GetChildAt(0).GetReference(), ChildA.GetReference());
		CHECK_EQUAL(Root->GetChildAt(1).GetReference(), ChildB.GetReference());
		CHECK_EQUAL(Root->GetFirstChild().GetReference(), ChildA.GetReference());
		CHECK_EQUAL(ChildA->GetParent(), Root.GetReference());
		CHECK_EQUAL(ChildB->GetParent(), Root.GetReference());
		CHECK_EQUAL(Root->GetParent(), static_cast<FUAFAnimNode*>(nullptr));
	}

	// Graph destruction
	{
		FUAFAnimGraphUpdateContext Context(HostObject, VariablesOwner, GCReferences, 0.0f);
		ChildB = nullptr;
		ChildA = nullptr;
		Root = nullptr;
	}
}

TEST_CASE("FUAFAnimNode.RemoveChild", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;
	using namespace UE::UAF::AnimNodeTests;

	UObject* HostObject = nullptr;
	FUAFAssetInstance* VariablesOwner = nullptr;
	FUAFAnimNodeReferenceCollector GCReferences;

	FUAFAnimNodePtr Root;
	FUAFAnimNodePtr ChildA;
	FUAFAnimNodePtr ChildB;
	FUAFAnimNodePtr ChildC;
	FUAFAnimNodePtr Stranger;

	{
		FUAFAnimGraphUpdateContext Context(HostObject, VariablesOwner, GCReferences, 0.033f);

		Root = MakeAnimNode<FTestNode>(Context);
		ChildA = MakeAnimNode<FTestNode>(Context);
		ChildB = MakeAnimNode<FTestNode>(Context);
		ChildC = MakeAnimNode<FTestNode>(Context);
		Stranger = MakeAnimNode<FTestNode>(Context);

		FTestNode* RootRaw = static_cast<FTestNode*>(Root.GetReference());
		RootRaw->TestAddChild(ChildA);
		RootRaw->TestAddChild(ChildB);
		RootRaw->TestAddChild(ChildC);

		// Removing a node that isn't a child returns false and doesn't mutate the list
		CHECK_FALSE(RootRaw->TestRemoveChild(Stranger));
		CHECK_EQUAL(Root->GetNumChildren(), 3);

		// Removing nullptr returns false
		CHECK_FALSE(RootRaw->TestRemoveChild(FUAFAnimNodePtr()));

		// Remove the middle child
		const bool bRemoved = RootRaw->TestRemoveChild(ChildB);
		CHECK(bRemoved);
		CHECK_EQUAL(Root->GetNumChildren(), 2);
		CHECK_EQUAL(Root->GetChildAt(0).GetReference(), ChildA.GetReference());
		CHECK_EQUAL(Root->GetChildAt(1).GetReference(), ChildC.GetReference());
		CHECK_EQUAL(ChildB->GetParent(), static_cast<FUAFAnimNode*>(nullptr));
		CHECK_EQUAL(ChildA->GetParent(), Root.GetReference());
		CHECK_EQUAL(ChildC->GetParent(), Root.GetReference());
	}

	// Graph destruction
	{
		FUAFAnimGraphUpdateContext Context(HostObject, VariablesOwner, GCReferences, 0.0f);
		Stranger = nullptr;
		ChildC = nullptr;
		ChildB = nullptr;
		ChildA = nullptr;
		Root = nullptr;
	}
}

TEST_CASE("FUAFAnimNode.RemoveChildAt", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;
	using namespace UE::UAF::AnimNodeTests;

	UObject* HostObject = nullptr;
	FUAFAssetInstance* VariablesOwner = nullptr;
	FUAFAnimNodeReferenceCollector GCReferences;

	FUAFAnimNodePtr Root;
	FUAFAnimNodePtr ChildA;
	FUAFAnimNodePtr ChildB;
	FUAFAnimNodePtr ChildC;

	{
		FUAFAnimGraphUpdateContext Context(HostObject, VariablesOwner, GCReferences, 0.033f);

		Root = MakeAnimNode<FTestNode>(Context);
		ChildA = MakeAnimNode<FTestNode>(Context);
		ChildB = MakeAnimNode<FTestNode>(Context);
		ChildC = MakeAnimNode<FTestNode>(Context);

		FTestNode* RootRaw = static_cast<FTestNode*>(Root.GetReference());
		RootRaw->TestAddChild(ChildA);
		RootRaw->TestAddChild(ChildB);
		RootRaw->TestAddChild(ChildC);

		// Remove the first child by index
		RootRaw->TestRemoveChildAt(0);

		CHECK_EQUAL(Root->GetNumChildren(), 2);
		CHECK_EQUAL(Root->GetChildAt(0).GetReference(), ChildB.GetReference());
		CHECK_EQUAL(Root->GetChildAt(1).GetReference(), ChildC.GetReference());
		CHECK_EQUAL(ChildA->GetParent(), static_cast<FUAFAnimNode*>(nullptr));
		CHECK_EQUAL(ChildB->GetParent(), Root.GetReference());
		CHECK_EQUAL(ChildC->GetParent(), Root.GetReference());
	}

	// Graph destruction
	{
		FUAFAnimGraphUpdateContext Context(HostObject, VariablesOwner, GCReferences, 0.0f);
		ChildC = nullptr;
		ChildB = nullptr;
		ChildA = nullptr;
		Root = nullptr;
	}
}

TEST_CASE("FUAFAnimNode.SetChildAt", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;
	using namespace UE::UAF::AnimNodeTests;

	UObject* HostObject = nullptr;
	FUAFAssetInstance* VariablesOwner = nullptr;
	FUAFAnimNodeReferenceCollector GCReferences;

	FUAFAnimNodePtr Root;
	FUAFAnimNodePtr ChildA;
	FUAFAnimNodePtr ChildB;
	FUAFAnimNodePtr Replacement;

	{
		FUAFAnimGraphUpdateContext Context(HostObject, VariablesOwner, GCReferences, 0.033f);

		Root = MakeAnimNode<FTestNode>(Context);
		ChildA = MakeAnimNode<FTestNode>(Context);
		ChildB = MakeAnimNode<FTestNode>(Context);
		Replacement = MakeAnimNode<FTestNode>(Context);

		FTestNode* RootRaw = static_cast<FTestNode*>(Root.GetReference());
		RootRaw->TestAddChild(ChildA);
		RootRaw->TestAddChild(ChildB);

		// Replace the second child
		RootRaw->TestSetChildAt(1, Replacement);

		CHECK_EQUAL(Root->GetNumChildren(), 2);
		CHECK_EQUAL(Root->GetChildAt(0).GetReference(), ChildA.GetReference());
		CHECK_EQUAL(Root->GetChildAt(1).GetReference(), Replacement.GetReference());
		CHECK_EQUAL(ChildA->GetParent(), Root.GetReference());
		CHECK_EQUAL(ChildB->GetParent(), static_cast<FUAFAnimNode*>(nullptr));
		CHECK_EQUAL(Replacement->GetParent(), Root.GetReference());
	}

	// Graph destruction
	{
		FUAFAnimGraphUpdateContext Context(HostObject, VariablesOwner, GCReferences, 0.0f);
		Replacement = nullptr;
		ChildB = nullptr;
		ChildA = nullptr;
		Root = nullptr;
	}
}

TEST_CASE("FUAFAnimNode.ResetChildren", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;
	using namespace UE::UAF::AnimNodeTests;

	UObject* HostObject = nullptr;
	FUAFAssetInstance* VariablesOwner = nullptr;
	FUAFAnimNodeReferenceCollector GCReferences;

	FUAFAnimNodePtr Root;
	FUAFAnimNodePtr ChildA;
	FUAFAnimNodePtr ChildB;
	FUAFAnimNodePtr ChildC;

	{
		FUAFAnimGraphUpdateContext Context(HostObject, VariablesOwner, GCReferences, 0.033f);

		Root = MakeAnimNode<FTestNode>(Context);
		ChildA = MakeAnimNode<FTestNode>(Context);
		ChildB = MakeAnimNode<FTestNode>(Context);
		ChildC = MakeAnimNode<FTestNode>(Context);

		FTestNode* RootRaw = static_cast<FTestNode*>(Root.GetReference());
		RootRaw->TestAddChild(ChildA);
		RootRaw->TestAddChild(ChildB);
		RootRaw->TestAddChild(ChildC);

		REQUIRE(Root->GetNumChildren() == 3);

		RootRaw->TestResetChildren();

		CHECK_FALSE(Root->HasChildren());
		CHECK_EQUAL(Root->GetNumChildren(), 0);
		CHECK_EQUAL(ChildA->GetParent(), static_cast<FUAFAnimNode*>(nullptr));
		CHECK_EQUAL(ChildB->GetParent(), static_cast<FUAFAnimNode*>(nullptr));
		CHECK_EQUAL(ChildC->GetParent(), static_cast<FUAFAnimNode*>(nullptr));
	}

	// Graph destruction
	{
		FUAFAnimGraphUpdateContext Context(HostObject, VariablesOwner, GCReferences, 0.0f);
		ChildC = nullptr;
		ChildB = nullptr;
		ChildA = nullptr;
		Root = nullptr;
	}
}

TEST_CASE("FUAFAnimNode.ReplaceChildren.Delta", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;
	using namespace UE::UAF::AnimNodeTests;

	UObject* HostObject = nullptr;
	FUAFAssetInstance* VariablesOwner = nullptr;
	FUAFAnimNodeReferenceCollector GCReferences;

	FUAFAnimNodePtr Root;
	FUAFAnimNodePtr ChildA;
	FUAFAnimNodePtr ChildB;
	FUAFAnimNodePtr ChildC;

	{
		FUAFAnimGraphUpdateContext Context(HostObject, VariablesOwner, GCReferences, 0.033f);

		Root = MakeAnimNode<FTestNode>(Context);
		ChildA = MakeAnimNode<FTestNode>(Context);
		ChildB = MakeAnimNode<FTestNode>(Context);
		ChildC = MakeAnimNode<FTestNode>(Context);

		FTestNode* RootRaw = static_cast<FTestNode*>(Root.GetReference());

		// Growing from an empty list attaches every child
		{
			const TArray<FUAFAnimNodePtr> NewChildren = { ChildA, ChildB };
			CHECK(RootRaw->TestReplaceChildren(NewChildren));

			CHECK_EQUAL(Root->GetNumChildren(), 2);
			CHECK_EQUAL(Root->GetChildAt(0).GetReference(), ChildA.GetReference());
			CHECK_EQUAL(Root->GetChildAt(1).GetReference(), ChildB.GetReference());
			CHECK_EQUAL(ChildA->GetParent(), Root.GetReference());
			CHECK_EQUAL(ChildB->GetParent(), Root.GetReference());
		}

		// Submitting the same list reports no change and leaves the children attached
		{
			const TArray<FUAFAnimNodePtr> SameChildren = { ChildA, ChildB };
			CHECK_FALSE(RootRaw->TestReplaceChildren(SameChildren));

			CHECK_EQUAL(Root->GetNumChildren(), 2);
			CHECK_EQUAL(Root->GetChildAt(0).GetReference(), ChildA.GetReference());
			CHECK_EQUAL(Root->GetChildAt(1).GetReference(), ChildB.GetReference());
			CHECK_EQUAL(ChildA->GetParent(), Root.GetReference());
			CHECK_EQUAL(ChildB->GetParent(), Root.GetReference());
		}

		// A partial overlap detaches what leaves, keeps what stays and attaches what arrives
		{
			const TArray<FUAFAnimNodePtr> NewChildren = { ChildB, ChildC };
			CHECK(RootRaw->TestReplaceChildren(NewChildren));

			CHECK_EQUAL(Root->GetNumChildren(), 2);
			CHECK_EQUAL(Root->GetChildAt(0).GetReference(), ChildB.GetReference());
			CHECK_EQUAL(Root->GetChildAt(1).GetReference(), ChildC.GetReference());
			CHECK_EQUAL(ChildA->GetParent(), static_cast<FUAFAnimNode*>(nullptr));
			CHECK_EQUAL(ChildB->GetParent(), Root.GetReference());
			CHECK_EQUAL(ChildC->GetParent(), Root.GetReference());
		}

		// Re-ordering the same children is a change since the order drives the traversal order
		{
			const TArray<FUAFAnimNodePtr> NewChildren = { ChildC, ChildB };
			CHECK(RootRaw->TestReplaceChildren(NewChildren));

			CHECK_EQUAL(Root->GetNumChildren(), 2);
			CHECK_EQUAL(Root->GetChildAt(0).GetReference(), ChildC.GetReference());
			CHECK_EQUAL(Root->GetChildAt(1).GetReference(), ChildB.GetReference());
			CHECK_EQUAL(ChildB->GetParent(), Root.GetReference());
			CHECK_EQUAL(ChildC->GetParent(), Root.GetReference());
		}

		// Shrinking detaches the children that no longer fit
		{
			const TArray<FUAFAnimNodePtr> NewChildren = { ChildC };
			CHECK(RootRaw->TestReplaceChildren(NewChildren));

			CHECK_EQUAL(Root->GetNumChildren(), 1);
			CHECK_EQUAL(Root->GetChildAt(0).GetReference(), ChildC.GetReference());
			CHECK_EQUAL(ChildB->GetParent(), static_cast<FUAFAnimNode*>(nullptr));
			CHECK_EQUAL(ChildC->GetParent(), Root.GetReference());
		}

		// Growing back re-attaches without disturbing the child we kept
		{
			const TArray<FUAFAnimNodePtr> NewChildren = { ChildC, ChildA, ChildB };
			CHECK(RootRaw->TestReplaceChildren(NewChildren));

			CHECK_EQUAL(Root->GetNumChildren(), 3);
			CHECK_EQUAL(Root->GetChildAt(0).GetReference(), ChildC.GetReference());
			CHECK_EQUAL(Root->GetChildAt(1).GetReference(), ChildA.GetReference());
			CHECK_EQUAL(Root->GetChildAt(2).GetReference(), ChildB.GetReference());
			CHECK_EQUAL(ChildA->GetParent(), Root.GetReference());
			CHECK_EQUAL(ChildB->GetParent(), Root.GetReference());
			CHECK_EQUAL(ChildC->GetParent(), Root.GetReference());
		}
	}

	// Graph destruction
	{
		FUAFAnimGraphUpdateContext Context(HostObject, VariablesOwner, GCReferences, 0.0f);
		ChildC = nullptr;
		ChildB = nullptr;
		ChildA = nullptr;
		Root = nullptr;
	}
}

TEST_CASE("FUAFAnimNode.ReplaceChildren.Empty", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;
	using namespace UE::UAF::AnimNodeTests;

	UObject* HostObject = nullptr;
	FUAFAssetInstance* VariablesOwner = nullptr;
	FUAFAnimNodeReferenceCollector GCReferences;

	FUAFAnimNodePtr Root;
	FUAFAnimNodePtr ChildA;
	FUAFAnimNodePtr ChildB;

	{
		FUAFAnimGraphUpdateContext Context(HostObject, VariablesOwner, GCReferences, 0.033f);

		Root = MakeAnimNode<FTestNode>(Context);
		ChildA = MakeAnimNode<FTestNode>(Context);
		ChildB = MakeAnimNode<FTestNode>(Context);

		FTestNode* RootRaw = static_cast<FTestNode*>(Root.GetReference());

		// An empty list on a node without children reports no change
		CHECK_FALSE(RootRaw->TestReplaceChildren(TConstArrayView<FUAFAnimNodePtr>()));
		CHECK_FALSE(Root->HasChildren());

		RootRaw->TestAddChild(ChildA);
		RootRaw->TestAddChild(ChildB);
		REQUIRE(Root->GetNumChildren() == 2);

		// An empty list detaches every child
		CHECK(RootRaw->TestReplaceChildren(TConstArrayView<FUAFAnimNodePtr>()));

		CHECK_FALSE(Root->HasChildren());
		CHECK_EQUAL(Root->GetNumChildren(), 0);
		CHECK_EQUAL(ChildA->GetParent(), static_cast<FUAFAnimNode*>(nullptr));
		CHECK_EQUAL(ChildB->GetParent(), static_cast<FUAFAnimNode*>(nullptr));

		// The list is already empty, nothing left to change
		CHECK_FALSE(RootRaw->TestReplaceChildren(TConstArrayView<FUAFAnimNodePtr>()));
	}

	// Graph destruction
	{
		FUAFAnimGraphUpdateContext Context(HostObject, VariablesOwner, GCReferences, 0.0f);
		ChildB = nullptr;
		ChildA = nullptr;
		Root = nullptr;
	}
}

TEST_CASE("FUAFAnimNode.ReplaceChildren.NullEntries", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;
	using namespace UE::UAF::AnimNodeTests;

	UObject* HostObject = nullptr;
	FUAFAssetInstance* VariablesOwner = nullptr;
	FUAFAnimNodeReferenceCollector GCReferences;

	FUAFAnimNodePtr Root;
	FUAFAnimNodePtr ChildA;
	FUAFAnimNodePtr ChildB;

	{
		FUAFAnimGraphUpdateContext Context(HostObject, VariablesOwner, GCReferences, 0.033f);

		Root = MakeAnimNode<FTestNode>(Context);
		ChildA = MakeAnimNode<FTestNode>(Context);
		ChildB = MakeAnimNode<FTestNode>(Context);

		FTestNode* RootRaw = static_cast<FTestNode*>(Root.GetReference());

		// Null entries hold a slot, several of them are allowed since they are not duplicates
		{
			const TArray<FUAFAnimNodePtr> NewChildren = { ChildA, FUAFAnimNodePtr(), FUAFAnimNodePtr() };
			CHECK(RootRaw->TestReplaceChildren(NewChildren));

			CHECK_EQUAL(Root->GetNumChildren(), 3);
			CHECK_EQUAL(Root->GetChildAt(0).GetReference(), ChildA.GetReference());
			CHECK_EQUAL(Root->GetChildAt(1).GetReference(), static_cast<FUAFAnimNode*>(nullptr));
			CHECK_EQUAL(Root->GetChildAt(2).GetReference(), static_cast<FUAFAnimNode*>(nullptr));
			CHECK_EQUAL(ChildA->GetParent(), Root.GetReference());
		}

		// The same list with null entries still compares equal
		{
			const TArray<FUAFAnimNodePtr> SameChildren = { ChildA, FUAFAnimNodePtr(), FUAFAnimNodePtr() };
			CHECK_FALSE(RootRaw->TestReplaceChildren(SameChildren));
			CHECK_EQUAL(Root->GetNumChildren(), 3);
		}

		// Filling a null slot is a change
		{
			const TArray<FUAFAnimNodePtr> NewChildren = { ChildA, ChildB, FUAFAnimNodePtr() };
			CHECK(RootRaw->TestReplaceChildren(NewChildren));

			CHECK_EQUAL(Root->GetNumChildren(), 3);
			CHECK_EQUAL(Root->GetChildAt(1).GetReference(), ChildB.GetReference());
			CHECK_EQUAL(ChildA->GetParent(), Root.GetReference());
			CHECK_EQUAL(ChildB->GetParent(), Root.GetReference());
		}
	}

	// Graph destruction
	{
		FUAFAnimGraphUpdateContext Context(HostObject, VariablesOwner, GCReferences, 0.0f);
		ChildB = nullptr;
		ChildA = nullptr;
		Root = nullptr;
	}
}

// ---------------------------------------------------------------------------
// FindInterface
// ---------------------------------------------------------------------------

// A node that walks up to reach the node driving it has to skip modifiers, because a modifier wraps a
// pose without owning it. These cases pin both modes, including a run of several modifiers.
TEST_CASE("FUAFAnimNode.GetParent.SearchMode", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;
	using namespace UE::UAF::AnimNodeTests;

	UObject* HostObject = nullptr;
	FUAFAssetInstance* VariablesOwner = nullptr;
	FUAFAnimNodeReferenceCollector GCReferences;

	FUAFAnimNodePtr Root;
	FUAFAnimNodePtr OuterModifier;
	FUAFAnimNodePtr InnerModifier;
	FUAFAnimNodePtr Leaf;

	// Build: Root [ OuterModifier [ InnerModifier [ Leaf ] ] ]
	{
		FUAFAnimGraphUpdateContext Context(HostObject, VariablesOwner, GCReferences, 0.033f);

		Root = MakeAnimNode<FTestNode>(Context, /*Tag=*/0, /*bInImplementsInterface=*/false, /*bInIsModifier=*/false);
		OuterModifier = MakeAnimNode<FTestNode>(Context, 0, false, /*bInIsModifier=*/true);
		InnerModifier = MakeAnimNode<FTestNode>(Context, 0, false, /*bInIsModifier=*/true);
		Leaf = MakeAnimNode<FTestNode>(Context, 0, false, /*bInIsModifier=*/false);

		static_cast<FTestNode*>(InnerModifier.GetReference())->TestAddChild(Leaf);
		static_cast<FTestNode*>(OuterModifier.GetReference())->TestAddChild(InnerModifier);
		static_cast<FTestNode*>(Root.GetReference())->TestAddChild(OuterModifier);

		// TraverseAll stops on the wrapper, and matches the default
		CHECK_EQUAL(Leaf->GetParent(), InnerModifier.GetReference());
		CHECK_EQUAL(Leaf->GetParent(EUAFAnimNodeSearchMode::TraverseAll), InnerModifier.GetReference());

		// StopAtNonModifier collapses a whole run of modifiers down to the node above them
		CHECK_EQUAL(Leaf->GetParent(EUAFAnimNodeSearchMode::StopAtNonModifier), Root.GetReference());
		CHECK_EQUAL(InnerModifier->GetParent(EUAFAnimNodeSearchMode::StopAtNonModifier), Root.GetReference());

		// A modifier directly under a non-modifier resolves to it under either mode
		CHECK_EQUAL(OuterModifier->GetParent(), Root.GetReference());
		CHECK_EQUAL(OuterModifier->GetParent(EUAFAnimNodeSearchMode::StopAtNonModifier), Root.GetReference());

		// The root has no parent at all, under either mode
		CHECK_EQUAL(Root->GetParent(EUAFAnimNodeSearchMode::TraverseAll), static_cast<FUAFAnimNode*>(nullptr));
		CHECK_EQUAL(Root->GetParent(EUAFAnimNodeSearchMode::StopAtNonModifier), static_cast<FUAFAnimNode*>(nullptr));
	}

	// Graph destruction
	{
		FUAFAnimGraphUpdateContext Context(HostObject, VariablesOwner, GCReferences, 0.0f);
		Leaf = nullptr;
		InnerModifier = nullptr;
		OuterModifier = nullptr;
		Root = nullptr;
	}
}

TEST_CASE("FUAFAnimNode.FindInterface.TraverseAll", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;
	using namespace UE::UAF::AnimNodeTests;

	UObject* HostObject = nullptr;
	FUAFAssetInstance* VariablesOwner = nullptr;
	FUAFAnimNodeReferenceCollector GCReferences;

	FUAFAnimNodePtr Root;
	FUAFAnimNodePtr PlainA;
	FUAFAnimNodePtr InterfaceImpl;
	FUAFAnimNodePtr LonelyLeaf;

	{
		FUAFAnimGraphUpdateContext Context(HostObject, VariablesOwner, GCReferences, 0.033f);

		// Build tree:  Root [ PlainA [ InterfaceImpl ] ]
		Root = MakeAnimNode<FTestNode>(Context);
		PlainA = MakeAnimNode<FTestNode>(Context);
		InterfaceImpl = MakeAnimNode<FTestNode>(Context, /*Tag=*/42, /*bInImplementsInterface=*/true);
		LonelyLeaf = MakeAnimNode<FTestNode>(Context);

		static_cast<FTestNode*>(PlainA.GetReference())->TestAddChild(InterfaceImpl);
		static_cast<FTestNode*>(Root.GetReference())->TestAddChild(PlainA);

		// TraverseAll finds the deep implementer
		ITestNodeInterface* Found = Root->FindInterface<ITestNodeInterface>();
		REQUIRE(Found != nullptr);
		CHECK_EQUAL(Found->GetTag(), 42);

		// A leaf with no implementer in its sub-tree returns null
		ITestNodeInterface* NotFound = LonelyLeaf->FindInterface<ITestNodeInterface>();
		CHECK_EQUAL(NotFound, static_cast<ITestNodeInterface*>(nullptr));

		// Const overload returns the same address
		const FUAFAnimNode* ConstRoot = Root.GetReference();
		const ITestNodeInterface* ConstFound = ConstRoot->FindInterface<ITestNodeInterface>();
		CHECK_EQUAL(ConstFound, Found);
	}

	// Graph destruction
	{
		FUAFAnimGraphUpdateContext Context(HostObject, VariablesOwner, GCReferences, 0.0f);
		LonelyLeaf = nullptr;
		InterfaceImpl = nullptr;
		PlainA = nullptr;
		Root = nullptr;
	}
}

TEST_CASE("FUAFAnimNode.FindInterface.StopAtNonModifier", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;
	using namespace UE::UAF::AnimNodeTests;

	UObject* HostObject = nullptr;
	FUAFAssetInstance* VariablesOwner = nullptr;
	FUAFAnimNodeReferenceCollector GCReferences;

	// Case A: Root(modifier) -> Modifier child(no interface) -> ImplementerLeaf
	//   TraverseAll: finds the leaf.
	//   StopAtNonModifier: traverses through both modifier nodes and finds the leaf.
	{
		FUAFAnimNodePtr Root;
		FUAFAnimNodePtr Mid;
		FUAFAnimNodePtr ImplLeaf;

		{
			FUAFAnimGraphUpdateContext Context(HostObject, VariablesOwner, GCReferences, 0.033f);

			Root = MakeAnimNode<FTestNode>(Context, /*Tag=*/0, /*bInImplementsInterface=*/false, /*bInIsModifier=*/true);
			Mid = MakeAnimNode<FTestNode>(Context, 0, false, /*bInIsModifier=*/true);
			ImplLeaf = MakeAnimNode<FTestNode>(Context, /*Tag=*/7, /*bInImplementsInterface=*/true);

			static_cast<FTestNode*>(Mid.GetReference())->TestAddChild(ImplLeaf);
			static_cast<FTestNode*>(Root.GetReference())->TestAddChild(Mid);

			ITestNodeInterface* FoundAll = Root->FindInterface<ITestNodeInterface>(EUAFAnimNodeSearchMode::TraverseAll);
			REQUIRE(FoundAll != nullptr);
			CHECK_EQUAL(FoundAll->GetTag(), 7);

			ITestNodeInterface* FoundModifiers = Root->FindInterface<ITestNodeInterface>(EUAFAnimNodeSearchMode::StopAtNonModifier);
			REQUIRE(FoundModifiers != nullptr);
			CHECK_EQUAL(FoundModifiers->GetTag(), 7);
		}

		// Graph destruction
		{
			FUAFAnimGraphUpdateContext Context(HostObject, VariablesOwner, GCReferences, 0.0f);
			ImplLeaf = nullptr;
			Mid = nullptr;
			Root = nullptr;
		}
	}

	// Case B: Root(modifier) -> NonModifier child(no interface) -> ImplementerLeaf
	//   TraverseAll: finds the leaf.
	//   StopAtNonModifier: stops after the non-modifier mid-node and returns null.
	{
		FUAFAnimNodePtr Root;
		FUAFAnimNodePtr Mid;
		FUAFAnimNodePtr ImplLeaf;

		{
			FUAFAnimGraphUpdateContext Context(HostObject, VariablesOwner, GCReferences, 0.033f);

			Root = MakeAnimNode<FTestNode>(Context, 0, false, /*bInIsModifier=*/true);
			Mid = MakeAnimNode<FTestNode>(Context, 0, false, /*bInIsModifier=*/false);
			ImplLeaf = MakeAnimNode<FTestNode>(Context, /*Tag=*/13, /*bInImplementsInterface=*/true);

			static_cast<FTestNode*>(Mid.GetReference())->TestAddChild(ImplLeaf);
			static_cast<FTestNode*>(Root.GetReference())->TestAddChild(Mid);

			ITestNodeInterface* FoundAll = Root->FindInterface<ITestNodeInterface>(EUAFAnimNodeSearchMode::TraverseAll);
			REQUIRE(FoundAll != nullptr);
			CHECK_EQUAL(FoundAll->GetTag(), 13);

			ITestNodeInterface* FoundModifiers = Root->FindInterface<ITestNodeInterface>(EUAFAnimNodeSearchMode::StopAtNonModifier);
			CHECK_EQUAL(FoundModifiers, static_cast<ITestNodeInterface*>(nullptr));
		}

		// Graph destruction
		{
			FUAFAnimGraphUpdateContext Context(HostObject, VariablesOwner, GCReferences, 0.0f);
			ImplLeaf = nullptr;
			Mid = nullptr;
			Root = nullptr;
		}
	}

	// Case C: Self implements the interface — StopAtNonModifier returns immediately even from
	// a non-modifier root, because the root is queried before the modifier check fires.
	{
		FUAFAnimNodePtr Root;

		{
			FUAFAnimGraphUpdateContext Context(HostObject, VariablesOwner, GCReferences, 0.033f);

			Root = MakeAnimNode<FTestNode>(Context, /*Tag=*/99, /*bInImplementsInterface=*/true, /*bInIsModifier=*/false);

			ITestNodeInterface* FoundAll = Root->FindInterface<ITestNodeInterface>(EUAFAnimNodeSearchMode::TraverseAll);
			REQUIRE(FoundAll != nullptr);
			CHECK_EQUAL(FoundAll->GetTag(), 99);

			ITestNodeInterface* FoundModifiers = Root->FindInterface<ITestNodeInterface>(EUAFAnimNodeSearchMode::StopAtNonModifier);
			REQUIRE(FoundModifiers != nullptr);
			CHECK_EQUAL(FoundModifiers->GetTag(), 99);
		}

		// Graph destruction
		{
			FUAFAnimGraphUpdateContext Context(HostObject, VariablesOwner, GCReferences, 0.0f);
			Root = nullptr;
		}
	}
}

// ---------------------------------------------------------------------------
// Cast / CastChecked
// ---------------------------------------------------------------------------

TEST_CASE("FUAFAnimNode.Cast", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;
	using namespace UE::UAF::AnimNodeTests;

	UObject* HostObject = nullptr;
	FUAFAssetInstance* VariablesOwner = nullptr;
	FUAFAnimNodeReferenceCollector GCReferences;

	FUAFAnimNodePtr Implementer;
	FUAFAnimNodePtr Plain;

	{
		FUAFAnimGraphUpdateContext Context(HostObject, VariablesOwner, GCReferences, 0.033f);

		Implementer = MakeAnimNode<FTestNode>(Context, /*Tag=*/123, /*bInImplementsInterface=*/true);
		Plain = MakeAnimNode<FTestNode>(Context);

		// Direct cast on an implementing node returns non-null and round-trips the tag
		ITestNodeInterface* Direct = Cast<ITestNodeInterface>(Implementer.GetReference());
		REQUIRE(Direct != nullptr);
		CHECK_EQUAL(Direct->GetTag(), 123);

		// Cast on a non-implementing node returns null
		ITestNodeInterface* Missing = Cast<ITestNodeInterface>(Plain.GetReference());
		CHECK_EQUAL(Missing, static_cast<ITestNodeInterface*>(nullptr));

		// Cast on a null node pointer returns null
		ITestNodeInterface* NullCast = Cast<ITestNodeInterface>(static_cast<FUAFAnimNode*>(nullptr));
		CHECK_EQUAL(NullCast, static_cast<ITestNodeInterface*>(nullptr));

		// Const overload returns the same address
		const FUAFAnimNode* ConstNode = Implementer.GetReference();
		const ITestNodeInterface* ConstDirect = Cast<ITestNodeInterface>(ConstNode);
		CHECK_EQUAL(ConstDirect, Direct);
	}

	// Graph destruction
	{
		FUAFAnimGraphUpdateContext Context(HostObject, VariablesOwner, GCReferences, 0.0f);
		Plain = nullptr;
		Implementer = nullptr;
	}
}

TEST_CASE("FUAFAnimNode.CastChecked", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;
	using namespace UE::UAF::AnimNodeTests;

	UObject* HostObject = nullptr;
	FUAFAssetInstance* VariablesOwner = nullptr;
	FUAFAnimNodeReferenceCollector GCReferences;

	FUAFAnimNodePtr Implementer;

	{
		FUAFAnimGraphUpdateContext Context(HostObject, VariablesOwner, GCReferences, 0.033f);

		Implementer = MakeAnimNode<FTestNode>(Context, /*Tag=*/77, /*bInImplementsInterface=*/true);

		// CastChecked on an implementing node returns the same pointer as Cast
		ITestNodeInterface* Direct = Cast<ITestNodeInterface>(Implementer.GetReference());
		ITestNodeInterface* Checked = CastChecked<ITestNodeInterface>(Implementer.GetReference());
		REQUIRE(Checked != nullptr);
		CHECK_EQUAL(Checked, Direct);
		CHECK_EQUAL(Checked->GetTag(), 77);

		// CastChecked on a null node pointer returns null without asserting
		ITestNodeInterface* NullChecked = CastChecked<ITestNodeInterface>(static_cast<FUAFAnimNode*>(nullptr));
		CHECK_EQUAL(NullChecked, static_cast<ITestNodeInterface*>(nullptr));

		// Const overload
		const FUAFAnimNode* ConstNode = Implementer.GetReference();
		const ITestNodeInterface* ConstChecked = CastChecked<ITestNodeInterface>(ConstNode);
		CHECK_EQUAL(ConstChecked, Direct);
	}

	// Graph destruction
	{
		FUAFAnimGraphUpdateContext Context(HostObject, VariablesOwner, GCReferences, 0.0f);
		Implementer = nullptr;
	}
}

// ---------------------------------------------------------------------------
// Debug update-state predicates
// ---------------------------------------------------------------------------

#if DO_CHECK
TEST_CASE("FUAFAnimNode.UpdateState", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;
	using namespace UE::UAF::AnimNodeTests;

	UObject* HostObject = nullptr;
	FUAFAssetInstance* VariablesOwner = nullptr;
	FUAFAnimNodeReferenceCollector GCReferences;

	FUAFAnimNodePtr Root;
	FUAFAnimNodePtr Child;

	TArray<FUpdateStateSample> RootSamples;
	TArray<FUpdateStateSample> ChildSamples;

	// Build a small Root [ Child ] tree
	{
		FUAFAnimGraphUpdateContext Context(HostObject, VariablesOwner, GCReferences, 0.033f);

		Root = MakeAnimNode<FTestNode>(Context);
		Child = MakeAnimNode<FTestNode>(Context);

		FTestNode* RootRaw = static_cast<FTestNode*>(Root.GetReference());
		FTestNode* ChildRaw = static_cast<FTestNode*>(Child.GetReference());

		RootRaw->StateSink = &RootSamples;
		ChildRaw->StateSink = &ChildSamples;

		RootRaw->TestAddChild(Child);

		// Before any update has run, HasUpdatedOnce should be false on both nodes.
		// HasUpdatedOnce does not query the TLS context so it is safe to call here.
		CHECK_FALSE(Root->HasUpdatedOnce());
		CHECK_FALSE(Child->HasUpdatedOnce());
	}

	// Update
	{
		FUAFAnimGraphUpdateContext Context(HostObject, VariablesOwner, GCReferences, 0.033f);
		UpdateGraph(Context, *Root);
	}

	// Each node sees one Pre and one Post visit
	REQUIRE(RootSamples.Num() == 2);
	REQUIRE(ChildSamples.Num() == 2);

	const auto CheckPreSample = [](const FUpdateStateSample& Sample)
	{
		// Inside its own PreUpdate, the node is the active node and the counter has
		// not yet been bumped past the previous PreUpdateCounter (still equal to PostUpdateCounter).
		CHECK_EQUAL(FCString::Strcmp(Sample.Phase, TEXT("Pre")), 0);
		CHECK(Sample.bIsPreUpdating);
		CHECK_FALSE(Sample.bIsPostUpdating);
		CHECK_FALSE(Sample.bHasPreUpdated);
		CHECK_FALSE(Sample.bHasPostUpdated);
	};

	const auto CheckPostSample = [](const FUpdateStateSample& Sample)
	{
		// Inside its own PostUpdate, PreUpdateCounter has been bumped but PostUpdateCounter has not.
		CHECK_EQUAL(FCString::Strcmp(Sample.Phase, TEXT("Post")), 0);
		CHECK_FALSE(Sample.bIsPreUpdating);
		CHECK(Sample.bIsPostUpdating);
		CHECK(Sample.bHasPreUpdated);
		CHECK_FALSE(Sample.bHasPostUpdated);
		CHECK(Sample.bHasUpdatedOnce);
	};

	CheckPreSample(RootSamples[0]);
	CheckPostSample(RootSamples[1]);
	CheckPreSample(ChildSamples[0]);
	CheckPostSample(ChildSamples[1]);

	// After UpdateGraph returns, the node has been updated at least once
	CHECK(Root->HasUpdatedOnce());
	CHECK(Child->HasUpdatedOnce());

	// Graph destruction
	{
		FUAFAnimGraphUpdateContext Context(HostObject, VariablesOwner, GCReferences, 0.0f);
		Child = nullptr;
		Root = nullptr;
	}
}
#endif
