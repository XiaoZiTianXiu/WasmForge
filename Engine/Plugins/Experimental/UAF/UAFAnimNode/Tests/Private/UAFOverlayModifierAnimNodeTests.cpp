// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "CoreMinimal.h"
#include "TestHarness.h"

#include "Animation/AnimTypes.h"
#include "UAFAnimNodeTests.h"
#include "UAFAssetInstance.h"
#include "UAF/AnimNodeCore/UAFAnimNodeReferenceCollector.h"
#include "UAF/AnimNodeCore/UAFAnimNodeUpdate.h"
#include "UAF/AnimNodeCore/UAFOverlayModifierAnimNode.h"
#include "UAF/AnimOpCore/UAFAnimOpListBase.h"
#include "UAF/AnimOps/UAFBlendTwoAnimOp.h"
#include "UAF/AnimOps/UAFDuplicatePoseAnimOp.h"
#include "UAF/AnimOps/UAFNullAnimOp.h"
#include "Animation/BuiltInAttributeTypes.h"
#include "Logging/LogScopedVerbosityOverride.h"
#include "TestMacros/Assertions.h"
#include "UAF/AbstractSkeleton/AbstractSkeletonLabelCollection.h"
#include "UObject/StrongObjectPtr.h"
#include "UObject/UnrealType.h"

#include <catch2/catch_test_macros.hpp>

namespace UE::UAF::OverlayModifierTests
{
	// Produces one output, which is the input pose the overlay blends against
	class FTestLeafNode : public FUAFAnimNode
	{
	public:
		explicit FTestLeafNode(FUAFAnimGraphUpdateContext& Context)
			: FUAFAnimNode(Context)
		{
			InitializeAs<FTestLeafNode>(Context);

			// A leaf must produce an output
			SetPostAnimOp(&PostOp);
		}

		Tests::FUAFDummyPostAnimOp PostOp;
	};

	// The smallest node that an overlay can wrap: one AnimOp that consumes the input pose and produces
	// the modified pose
	struct FTestOverlayNode : public FUAFOverlayModifierAnimNode
	{
		FTestOverlayNode(FUAFAnimGraphUpdateContext& Context, const FUAFOverlayModifierAnimNodeDesc& InDesc, const FUAFAnimNodePtr& Child = nullptr)
			: FUAFOverlayModifierAnimNode(Context, InDesc)
			, ModifyOp(1)
		{
			InitializeAs<FTestOverlayNode>(Context);
			InitializeModifier(Context, InDesc, Child);

			SetPostAnimOp(&ModifyOp);
		}

		// SetChild is protected, and only the notify injection site may reach it, through FUAFAnimNodeInjectionAccess.
		// These tests stand in for that caller, so the test node opts in on its own behalf.
		void SetTestChild(FUAFAnimGraphUpdateContext& Context, const FUAFAnimNodePtr& Child)
		{
			SetChild(Context, Child);
		}

		Tests::FUAFDummyPostAnimOp ModifyOp;

		// How often an update had to assign this node's AnimOp. A hidden GetPostAnimOp keeps this at zero
		int32 NumAnimOpAssignments = 0;

	protected:
		virtual void PreUpdate(FUAFAnimGraphUpdateContext& Context) override
		{
			FUAFOverlayModifierAnimNode::PreUpdate(Context);

			// The idiom a real node uses. GetPostAnimOp has to report this node's own AnimOp rather
			// than the overlay chain, or the test below sees an assignment every frame
			if (GetPostAnimOp() != &ModifyOp)
			{
				SetPostAnimOp(&ModifyOp);
				NumAnimOpAssignments++;
			}
		}
	};

	// The mistake this suite guards against: a node that overrides PreUpdate and drops the chained call.
	// Its weight then stays at whatever the constructor computed, and frame one still looks correct
	struct FUnchainedOverlayNode : public FUAFOverlayModifierAnimNode
	{
		FUnchainedOverlayNode(FUAFAnimGraphUpdateContext& Context, const FUAFOverlayModifierAnimNodeDesc& InDesc, const FUAFAnimNodePtr& Child = nullptr)
			: FUAFOverlayModifierAnimNode(Context, InDesc)
			, ModifyOp(1)
		{
			InitializeAs<FUnchainedOverlayNode>(Context);
			InitializeModifier(Context, InDesc, Child);
		}

		Tests::FUAFDummyPostAnimOp ModifyOp;

	protected:
		virtual void PreUpdate(FUAFAnimGraphUpdateContext& Context) override
		{
			// Deliberately no FUAFOverlayModifierAnimNode::PreUpdate call
			if (GetPostAnimOp() != &ModifyOp)
			{
				SetPostAnimOp(&ModifyOp);
			}
		}
	};

	// Reads a property off an AnimOp by name. FUAFBlendTwoAnimOp keeps its alpha and its blend option
	// protected, and both are VisibleAnywhere UPROPERTYs, so reflection is the only way a test can see
	// what the overlay handed the blend. Returns Fallback when the property is not there
	template<typename ValueType>
	static ValueType ReadAnimOpProperty(const FUAFAnimOp& AnimOp, const TCHAR* PropertyName, ValueType Fallback)
	{
		const UScriptStruct* Struct = AnimOp.GetStruct();
		const FProperty* Property = Struct != nullptr ? Struct->FindPropertyByName(FName(PropertyName)) : nullptr;
		if (Property == nullptr)
		{
			return Fallback;
		}

		return *Property->ContainerPtrToValuePtr<ValueType>(&AnimOp);
	}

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

	// Owns an overlay node wrapping a leaf, plus the asset instance that resolves the bindable values.
	// Anim nodes must be created and destroyed inside a live update context, so every step opens its own
	// scope.
	struct FTestGraph
	{
		FUAFAssetInstance Instance;
		FUAFAnimNodeReferenceCollector GCReferences;
		FUAFOverlayModifierAnimNodeDesc Desc;
		FUAFAnimNodePtr Root;

		// The leaf attached as the overlay's input, owned by the overlay node. Null while the overlay
		// holds the null pose node that an unconnected pose pin gives it
		FTestLeafNode* Leaf = nullptr;

		FTestGraph()
		{
			// Keep the fade deterministic rather than rely on the engine wide default
			Desc.BlendSettings.BlendOption = EAlphaBlendOption::Linear;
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

		// Builds the overlay node. Hands it a leaf as its input unless bWithChild is false, which is what
		// an unconnected pose pin gives
		void Build(bool bWithChild = true)
		{
			FUAFAnimGraphUpdateContext Context(nullptr, &Instance, GCReferences, 0.0f);

			FUAFAnimNodePtr LeafNode;

			if (bWithChild)
			{
				LeafNode = MakeAnimNode<FTestLeafNode>(Context);
				Leaf = static_cast<FTestLeafNode*>(LeafNode.GetReference());
			}

			Root = MakeAnimNode<FTestOverlayNode>(Context, Desc, LeafNode);
		}

		// Attaches a leaf to a node that was built without one
		void AttachChild()
		{
			FUAFAnimGraphUpdateContext Context(nullptr, &Instance, GCReferences, 0.0f);

			FUAFAnimNodePtr LeafNode = MakeAnimNode<FTestLeafNode>(Context);

			Leaf = static_cast<FTestLeafNode*>(LeafNode.GetReference());
			GetOverlay().SetTestChild(Context, LeafNode);
		}

		// Releases the leaf, which puts the null pose node back in the overlay's child slot
		void DetachChild()
		{
			FUAFAnimGraphUpdateContext Context(nullptr, &Instance, GCReferences, 0.0f);

			Leaf = nullptr;
			GetOverlay().SetTestChild(Context, nullptr);
		}

		// Runs one update pass and returns the AnimOps the graph queued
		TArray<FUAFAnimOp*> Update(float DeltaTime = 0.0f)
		{
			FUAFAnimGraphUpdateContext Context(nullptr, &Instance, GCReferences, DeltaTime);
			return UpdateGraph(Context, *Root);
		}

		void Destroy()
		{
			FUAFAnimGraphUpdateContext Context(nullptr, &Instance, GCReferences, 0.0f);
			Root = nullptr;
		}

		[[nodiscard]] FTestOverlayNode& GetOverlay() const
		{
			return *static_cast<FTestOverlayNode*>(Root.GetReference());
		}

		// Returns the weight the overlay reports, which the Curve input type leaves unset
		[[nodiscard]] TOptional<float> GetWeight() const
		{
			return GetOverlay().GetOverlayWeight();
		}

		// Returns the weight the overlay reports, and fails the test when the overlay left it unset
		[[nodiscard]] float RequireWeight() const
		{
			const TOptional<float> Weight = GetWeight();
			REQUIRE(Weight.IsSet());
			return *Weight;
		}
	};
}

TEST_CASE("FUAFOverlayModifierAnimNode.DefaultsRunAtFullWeight", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;
	using namespace UE::UAF::OverlayModifierTests;

	FTestGraph Graph;
	Graph.Build();

	const TArray<FUAFAnimOp*> AnimOps = Graph.Update();

	// A node that leaves the overlay settings alone must behave as it did before it gained the overlay:
	// its own AnimOp, with no duplicate and no blend
	CHECK(FAnimWeight::IsFullWeight(Graph.RequireWeight()));
	REQUIRE(AnimOps.Num() == 2);
	CHECK_EQUAL(AnimOps[0], static_cast<FUAFAnimOp*>(&Graph.Leaf->PostOp));
	CHECK_EQUAL(AnimOps[1], static_cast<FUAFAnimOp*>(&Graph.GetOverlay().ModifyOp));

	Graph.Destroy();
}

TEST_CASE("FUAFOverlayModifierAnimNode.PartialWeightInstallsTheChain", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;
	using namespace UE::UAF::OverlayModifierTests;

	FTestGraph Graph;
	Graph.Desc.Alpha.SetConstantValue(0.5f);
	Graph.Build();

	const TArray<FUAFAnimOp*> AnimOps = Graph.Update();

	CHECK_EQUAL(Graph.RequireWeight(), 0.5f);
	REQUIRE(AnimOps.Num() == 2);

	// The overlay brackets the node's AnimOp with a copy of the input pose and a blend back towards it
	const TArray<const FUAFAnimOp*> Chain = GetChainAnimOps(AnimOps[1]);
	REQUIRE(Chain.Num() == 3);
	CHECK_EQUAL(Chain[0]->GetStruct(), FUAFDuplicatePoseAnimOp::StaticStruct());
	CHECK_EQUAL(Chain[1], static_cast<const FUAFAnimOp*>(&Graph.GetOverlay().ModifyOp));
	CHECK_EQUAL(Chain[2]->GetStruct(), FUAFBlendTwoAnimOp::StaticStruct());

	Graph.Destroy();
}

TEST_CASE("FUAFOverlayModifierAnimNode.BlendAppliesTheWeightWithoutEasingItAgain", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;
	using namespace UE::UAF::OverlayModifierTests;

	// 0.25 is chosen because every easing curve moves it. An earlier version of this class passed the
	// authored blend option through to the blend, which runs AlphaToBlendOption on the alpha it holds,
	// so HermiteCubic reached the poses as SmoothStep(0.25) = 0.15625. A test at 0.5 cannot see that,
	// because SmoothStep(0.5) is 0.5
	FTestGraph Graph;
	Graph.Desc.Alpha.SetConstantValue(0.25f);
	Graph.Build();

	const TArray<FUAFAnimOp*> AnimOps = Graph.Update();
	REQUIRE(AnimOps.Num() == 2);

	const TArray<const FUAFAnimOp*> Chain = GetChainAnimOps(AnimOps[1]);
	REQUIRE(Chain.Num() == 3);

	// The weight the node reports, the weight the blend holds, and the weight the blend applies must
	// all be the authored value. BlendSettings owns the only easing in the overlay
	CHECK_EQUAL(Graph.RequireWeight(), 0.25f);
	CHECK_EQUAL(ReadAnimOpProperty<float>(*Chain[2], TEXT("DesiredInterpolationAlpha"), -1.0f), 0.25f);
	CHECK_EQUAL(ReadAnimOpProperty<uint8>(*Chain[2], TEXT("BlendOption"), MAX_uint8), static_cast<uint8>(EAlphaBlendOption::Linear));

	Graph.Destroy();
}

TEST_CASE("FUAFOverlayModifierAnimNode.CurveAlwaysInstallsTheChain", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;
	using namespace UE::UAF::OverlayModifierTests;

	// A float attribute lives on the pose, so nothing at update time can read it. The node reports no
	// weight at all, and the chain has to be installed regardless, or the blend would have no second
	// pose to read the attribute from
	TStrongObjectPtr<UAbstractSkeletonLabelCollection> Collection(NewObject<UAbstractSkeletonLabelCollection>());
	REQUIRE(Collection->AddLabel(TEXT("OverlayAlpha"), FFloatAnimationAttribute::StaticStruct()));
	REQUIRE(Collection->GetLabels().Num() == 1);

	FTestGraph Graph;
	Graph.Desc.AlphaInputType = EAnimAlphaInputType::Curve;
	Graph.Desc.AlphaAttribute.LabelReference = FUAFLabelReference(Collection.Get(), Collection->GetLabels()[0].Guid);
	Graph.Build();

	const TArray<FUAFAnimOp*> AnimOps = Graph.Update();

	// An unset weight is what tells a caller to read the attribute instead of trusting a number
	CHECK_FALSE(Graph.GetWeight().IsSet());
	REQUIRE(AnimOps.Num() == 2);

	const TArray<const FUAFAnimOp*> Chain = GetChainAnimOps(AnimOps[1]);
	REQUIRE(Chain.Num() == 3);
	CHECK_EQUAL(Chain[1], static_cast<const FUAFAnimOp*>(&Graph.GetOverlay().ModifyOp));

	// The blend resolves the attribute itself, off input A, the untouched input pose
	CHECK_EQUAL(ReadAnimOpProperty<FName>(*Chain[2], TEXT("AlphaSourceCurveName"), NAME_None), FName(TEXT("OverlayAlpha")));
	CHECK_EQUAL(ReadAnimOpProperty<int8>(*Chain[2], TEXT("AlphaCurveInputIndex"), INDEX_NONE), 0);

	Graph.Destroy();
}

TEST_CASE("FUAFOverlayModifierAnimNode.UnsetCurveAttributeHoldsTheBlendAtZero", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;
	using namespace UE::UAF::OverlayModifierTests;

	// The Curve input type with no attribute label named. The chain still stands, because nothing knows
	// the weight in time to skip anything, but the blend has to hold at zero so the modifier stays
	// inactive. Nothing else sets the blend alpha in this mode, so the overlay has to set it explicitly

	// The overlay warns about the unset label. This test sets it up on purpose, so keep it out of the log
	FLogScopedVerbosityOverride AnimLogSuppressor(&LogAnimation, ELogVerbosity::Error);

	FTestGraph Graph;
	Graph.Desc.AlphaInputType = EAnimAlphaInputType::Curve;
	Graph.Build();

	const TArray<FUAFAnimOp*> AnimOps = Graph.Update();

	CHECK_FALSE(Graph.GetWeight().IsSet());
	REQUIRE(AnimOps.Num() == 2);

	const TArray<const FUAFAnimOp*> Chain = GetChainAnimOps(AnimOps[1]);
	REQUIRE(Chain.Num() == 3);

	// A name of None makes the blend fall back to its alpha, so that alpha decides the output pose
	CHECK_EQUAL(ReadAnimOpProperty<FName>(*Chain[2], TEXT("AlphaSourceCurveName"), NAME_None), FName(NAME_None));
	CHECK_EQUAL(ReadAnimOpProperty<float>(*Chain[2], TEXT("DesiredInterpolationAlpha"), -1.0f), 0.0f);

	Graph.Destroy();
}

TEST_CASE("FUAFOverlayModifierAnimNode.ZeroAlphaMakesAPassthrough", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;
	using namespace UE::UAF::OverlayModifierTests;

	FTestGraph Graph;
	Graph.Desc.Alpha.SetConstantValue(0.0f);
	Graph.Build();

	const TArray<FUAFAnimOp*> AnimOps = Graph.Update();

	// Only the leaf produces an AnimOp. The node's own AnimOp never runs
	CHECK_FALSE(FAnimWeight::IsRelevant(Graph.RequireWeight()));
	CHECK_EQUAL(AnimOps.Num(), 1);

	Graph.Destroy();
}

TEST_CASE("FUAFOverlayModifierAnimNode.DisabledBoolMakesAPassthrough", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;
	using namespace UE::UAF::OverlayModifierTests;

	FTestGraph Graph;
	Graph.Desc.AlphaInputType = EAnimAlphaInputType::Bool;
	Graph.Desc.bEnabled.SetConstantValue(false);
	Graph.Build();

	const TArray<FUAFAnimOp*> AnimOps = Graph.Update();

	// The first update snaps the fade, so a node that starts disabled never plays a frame of its effect
	CHECK_FALSE(FAnimWeight::IsRelevant(Graph.RequireWeight()));
	CHECK_EQUAL(AnimOps.Num(), 1);

	Graph.Destroy();
}

TEST_CASE("FUAFOverlayModifierAnimNode.EnabledBoolStartsAtFullWeight", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;
	using namespace UE::UAF::OverlayModifierTests;

	FTestGraph Graph;
	Graph.Desc.AlphaInputType = EAnimAlphaInputType::Bool;
	Graph.Desc.BlendSettings.BlendInTime = 1.0f;
	Graph.Build();

	Graph.Update();

	// A node that starts enabled must not fade in from zero
	CHECK(FAnimWeight::IsFullWeight(Graph.RequireWeight()));

	Graph.Destroy();
}

TEST_CASE("FUAFOverlayModifierAnimNode.BoolTogglesThroughAFade", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;
	using namespace UE::UAF::OverlayModifierTests;

	FTestGraph Graph;
	Graph.Desc.AlphaInputType = EAnimAlphaInputType::Bool;
	Graph.Desc.bEnabled.SetConstantValue(false);
	Graph.Desc.BlendSettings.BlendInTime = 1.0f;
	Graph.Desc.BlendSettings.BlendOutTime = 1.0f;
	Graph.Build();

	Graph.Update();
	CHECK_FALSE(FAnimWeight::IsRelevant(Graph.RequireWeight()));

	Graph.Desc.bEnabled.SetConstantValue(true);

	// Part way through the fade the overlay is relevant without being full, so the chain runs
	const TArray<FUAFAnimOp*> FadingAnimOps = Graph.Update(0.25f);
	const float FadingWeight = Graph.RequireWeight();

	CHECK(FAnimWeight::IsRelevant(FadingWeight));
	CHECK_FALSE(FAnimWeight::IsFullWeight(FadingWeight));

	REQUIRE(FadingAnimOps.Num() == 2);
	CHECK_EQUAL(GetChainAnimOps(FadingAnimOps[1]).Num(), 3);

	// The fade keeps advancing towards the target and stops there
	Graph.Update(0.25f);
	CHECK(Graph.RequireWeight() > FadingWeight);

	Graph.Update(1.0f);
	CHECK(FAnimWeight::IsFullWeight(Graph.RequireWeight()));

	Graph.Destroy();
}

TEST_CASE("FUAFOverlayModifierAnimNode.EvaluateAndDiscardKeepsTheChain", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;
	using namespace UE::UAF::OverlayModifierTests;

	FTestGraph Graph;
	Graph.Desc.Alpha.SetConstantValue(0.0f);
	Graph.Desc.DisabledMode = EUAFOverlayDisabledMode::EvaluateAndDiscard;
	Graph.Build();

	const TArray<FUAFAnimOp*> AnimOps = Graph.Update();

	// The AnimOp still runs at zero weight, and the blend throws its result away
	CHECK_FALSE(FAnimWeight::IsRelevant(Graph.RequireWeight()));
	REQUIRE(AnimOps.Num() == 2);
	CHECK_EQUAL(GetChainAnimOps(AnimOps[1]).Num(), 3);

	Graph.Destroy();
}

TEST_CASE("FUAFOverlayModifierAnimNode.NoChildBlendsAgainstTheNullPose", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;
	using namespace UE::UAF::OverlayModifierTests;

	FTestGraph Graph;
	Graph.Desc.Alpha.SetConstantValue(0.5f);
	Graph.Build(false);

	const TArray<FUAFAnimOp*> AnimOps = Graph.Update();

	// The modifier base puts the null pose node in the empty child slot, so the chain still has an input
	// pose to duplicate and blend back towards. The overlay itself never tests for a child
	REQUIRE(AnimOps.Num() == 2);
	CHECK_EQUAL(AnimOps[0], static_cast<FUAFAnimOp*>(FUAFNullAnimOp::Get()));
	CHECK_EQUAL(GetChainAnimOps(AnimOps[1]).Num(), 3);

	Graph.Destroy();
}

TEST_CASE("FUAFOverlayModifierAnimNode.ChildAttachedLaterInstallsTheChain", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;
	using namespace UE::UAF::OverlayModifierTests;

	FTestGraph Graph;
	Graph.Desc.Alpha.SetConstantValue(0.5f);
	Graph.Build(false);
	Graph.Update();

	// SetChild writes the post-AnimOp behind the overlay's back. The next PreUpdate has to repair it
	Graph.AttachChild();

	const TArray<FUAFAnimOp*> AnimOps = Graph.Update();

	REQUIRE(AnimOps.Num() == 2);
	CHECK_EQUAL(AnimOps[0], static_cast<FUAFAnimOp*>(&Graph.Leaf->PostOp));
	CHECK_EQUAL(GetChainAnimOps(AnimOps[1]).Num(), 3);

	Graph.Destroy();
}

TEST_CASE("FUAFOverlayModifierAnimNode.ChildRemovedFallsBackToTheNullPoseNode", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;
	using namespace UE::UAF::OverlayModifierTests;

	FTestGraph Graph;
	Graph.Desc.Alpha.SetConstantValue(0.5f);
	Graph.Build();
	Graph.Update();

	Graph.DetachChild();

	const TArray<FUAFAnimOp*> AnimOps = Graph.Update();

	// The null pose node takes the empty slot, so the chain keeps an input pose to read. The overlay has
	// to survive a detach without dropping the AnimOp it wraps
	REQUIRE(AnimOps.Num() == 2);
	CHECK_EQUAL(AnimOps[0], static_cast<FUAFAnimOp*>(FUAFNullAnimOp::Get()));
	CHECK_EQUAL(GetChainAnimOps(AnimOps[1]).Num(), 3);

	Graph.Destroy();
}

TEST_CASE("FUAFOverlayModifierAnimNode.GetPostAnimOpReportsTheNodeAnimOp", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;
	using namespace UE::UAF::OverlayModifierTests;

	FTestGraph Graph;
	Graph.Desc.Alpha.SetConstantValue(0.5f);
	Graph.Build();

	Graph.Update();
	Graph.Update();
	Graph.Update();

	// The constructor assigned the AnimOp. The hidden getter reports it rather than the overlay chain,
	// so a node that compares the two never assigns it again. A leaking chain would count three
	CHECK_EQUAL(Graph.GetOverlay().NumAnimOpAssignments, 0);
	CHECK_EQUAL(Graph.GetOverlay().GetPostAnimOp(), static_cast<FUAFAnimOp*>(&Graph.GetOverlay().ModifyOp));

	Graph.Destroy();
}

TEST_CASE("FUAFOverlayModifierAnimNode.WeightTracksTheAlphaEveryUpdate", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;
	using namespace UE::UAF::OverlayModifierTests;

	FTestGraph Graph;
	Graph.Build();

	Graph.Update();
	CHECK(FAnimWeight::IsFullWeight(Graph.RequireWeight()));

	// There is no change detection for bindable values, so the overlay has to read them every update
	Graph.Desc.Alpha.SetConstantValue(0.25f);
	Graph.Update();
	CHECK_EQUAL(Graph.RequireWeight(), 0.25f);

	Graph.Desc.Alpha.SetConstantValue(1.0f);
	Graph.Update();
	CHECK(FAnimWeight::IsFullWeight(Graph.RequireWeight()));

	Graph.Destroy();
}

TEST_CASE("FUAFOverlayModifierAnimNode.MissingChainedPreUpdateIsReported", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;
	using namespace UE::UAF::OverlayModifierTests;

	// A node that drops the chained PreUpdate call keeps its construction weight for the rest of its
	// life. Nothing about the output looks wrong on the first frame, so the update pass reports it
	FUAFAssetInstance Instance;
	FUAFAnimNodeReferenceCollector GCReferences;
	FUAFOverlayModifierAnimNodeDesc Desc;
	FUAFAnimNodePtr Root;

	{
		FUAFAnimGraphUpdateContext Context(nullptr, &Instance, GCReferences, 0.0f);

		FUAFAnimNodePtr Leaf = MakeAnimNode<FTestLeafNode>(Context);
		Root = MakeAnimNode<FUnchainedOverlayNode>(Context, Desc, Leaf);
	}

	{
		FUAFAnimGraphUpdateContext Context(nullptr, &Instance, GCReferences, 0.033f);
		CHECK_ENSURE(UpdateGraph(Context, *Root));
	}

	{
		FUAFAnimGraphUpdateContext Context(nullptr, &Instance, GCReferences, 0.0f);
		Root = nullptr;
	}
}

TEST_CASE("FUAFOverlayModifierAnimNode.ImplementsItsOwnInterface", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;
	using namespace UE::UAF::OverlayModifierTests;

	FTestGraph Graph;
	Graph.Build();

	// Both the overlay interface and the modifier interface it derives from resolve on the same node
	CHECK(Cast<FUAFOverlayModifierAnimNode>(Graph.Root.GetReference()) != nullptr);
	CHECK(Cast<FUAFModifierAnimNode>(Graph.Root.GetReference()) != nullptr);
	CHECK(Graph.Root->IsModifier());

	Graph.Destroy();
}
