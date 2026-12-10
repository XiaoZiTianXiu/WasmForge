// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "TestHarness.h"

#include "UAFLayerNodeContentStateTests.h"
#include "AnimNodes/IUAFLayerNode.h"
#include "AnimNodes/UAFLayerAnimNode.h"
#include "Curves/CurveFloat.h"
#include "StructUtils/InstancedStruct.h"
#include "UAF/AnimNodeCore/IUAFTransitionNode.h"
#include "UAF/AnimNodeCore/UAFAnimNode.h"
#include "UAF/AnimNodeCore/UAFAnimNodeDescEx.h"
#include "UAF/AnimNodeCore/UAFAnimNodeFactory.h"
#include "UAF/AnimNodeCore/UAFAnimNodeReferenceCollector.h"
#include "UAF/AnimNodeCore/UAFAnimNodeUpdate.h"
#include "UAF/AnimNodeCore/UAFModifierAnimNode.h"
#include "UAF/AnimNodes/IUAFAnimNodeTimeline.h"
#include "UAF/AnimNodes/IUAFNodeContentState.h"
#include "UAF/AnimNodes/UAFOverrideAssetSlotNode.h"
#include "UAF/AnimNodes/UAFScalePlayRateNode.h"
#include "UAF/AnimNodes/UAFSimpleTransitionNode.h"
#include "UAF/AnimNodes/UAFWritePoseToCacheNode.h"
#include "UAF/AnimOpCore/UAFAnimOp.h"
#include "UAF/AnimOps/UAFBlendRotationSpace.h"
#include "UAF/AnimOps/UAFBlendTwoAnimOp.h"
#include "UAF/AnimOps/UAFBlendTwoPerValueAnimOp.h"
#include "UAF/BlendMask/UAFSkeletonBlendMask.h"
#include "UObject/EnumProperty.h"
#include "UObject/Package.h"
#include "UObject/StrongObjectPtr.h"
#include "UObject/UnrealType.h"

#include <catch2/catch_test_macros.hpp>

namespace UE::UAF::Tests::NodeContentState
{
	using namespace UE::UAF::Layering;

	// Consumes InNumInputs poses and produces one
	struct FTestAnimOp : public FUAFAnimOp
	{
		UAF_DECLARE_ANIMOP(FTestAnimOp)

		explicit FTestAnimOp(uint8 InNumInputs)
			: FUAFAnimOp(InNumInputs, 1)
		{
			InitializeAs<FTestAnimOp>();
		}
	};

	// Stands in for the node of an override asset, its timeline drives the slot's automatic blend out
	class FTestTimelineNode : public FUAFAnimNode, public IUAFAnimNodeTimeline
	{
	public:
		FTestTimelineNode(FUAFAnimGraphUpdateContext& Context, float InDuration)
			: FUAFAnimNode(Context)
			, Duration(InDuration)
		{
			InitializeAs<FTestTimelineNode>(Context);
			SetPostAnimOp(&PostOp);
		}

		virtual void GetTimelineState(FUAFAnimNodeTimelineState& OutTimelineState) const override
		{
			OutTimelineState.CurrentTime = CurrentTime;
			OutTimelineState.Duration = Duration;
			OutTimelineState.bIsLooping = false;
			OutTimelineState.bHasFinished = CurrentTime >= Duration;
		}

		virtual void* GetInterface(FUAFAnimNodeInterfaceId Id, FUAFAnimNodeVisitorStack& VisitorStack) override
		{
			if (Id == IUAFAnimNodeTimeline::InterfaceId)
			{
				return static_cast<IUAFAnimNodeTimeline*>(this);
			}
			return FUAFAnimNode::GetInterface(Id, VisitorStack);
		}

	protected:
		virtual void PreUpdate(FUAFAnimGraphUpdateContext& Context) override
		{
			CurrentTime += Context.GetDeltaTime();
		}

	private:
		FTestAnimOp PostOp{0};
		float Duration = 1.0f;
		float CurrentTime = 0.0f;
	};

	class FTestLeafNode : public FUAFAnimNode
	{
	public:
		explicit FTestLeafNode(FUAFAnimGraphUpdateContext& Context)
			: FUAFAnimNode(Context)
		{
			InitializeAs<FTestLeafNode>(Context);
			SetPostAnimOp(&PostOp);
		}

	private:
		FTestAnimOp PostOp{0};
	};

	// Builds a new instance of its input when a test asks for it.
	// This modifier keeps the previous instance alive but does not update it.
	// A parent that keeps a pointer to the previous instance then reads stale state, not freed memory.
	class FTestRebuildInputModifierNode : public FUAFModifierAnimNode
	{
	public:
		FTestRebuildInputModifierNode(FUAFAnimGraphUpdateContext& Context, const FUAFTestRebuildInputModifierDesc& InDesc)
			: FUAFModifierAnimNode(Context)
			, Desc(InDesc)
		{
			InitializeAs<FTestRebuildInputModifierNode>(Context);
			InitializeModifier(Context, InDesc);
		}

		// Set to true to rebuild the input in the next update.
		bool bRebuildInputOnNextUpdate = false;

		// Set to build this desc in place of the input desc at the next rebuild.
		const FUAFAnimNodeDesc* ReplacementInputDesc = nullptr;

	protected:
		virtual void PreUpdate(FUAFAnimGraphUpdateContext& Context) override
		{
			if (bRebuildInputOnNextUpdate)
			{
				bRebuildInputOnNextUpdate = false;
				OldInput = GetChild();

				const FUAFAnimNodeDesc* InputDesc = ReplacementInputDesc != nullptr ? ReplacementInputDesc : Desc.Input.GetPtr();
				SetChild(Context, InputDesc != nullptr ? InputDesc->CreateInstance(Context) : FUAFAnimNodePtr());
			}
		}

		virtual void BeginDestroy(FUAFAnimGraphUpdateContext& Context) override
		{
			// OldInput is not a child, so the base class does not release it.
			// A release in the destructor triggers an ensure.
			OldInput = nullptr;

			FUAFModifierAnimNode::BeginDestroy(Context);
		}

	private:
		const FUAFTestRebuildInputModifierDesc& Desc;

		// The instance of the input before the last rebuild.
		FUAFAnimNodePtr OldInput;
	};

	// Provides the previous layer's pose for the layer to blend with, then consumes the layer's result
	class FTestRootNode : public FUAFAnimNode
	{
	public:
		FTestRootNode(FUAFAnimGraphUpdateContext& Context, const FUAFDefaultLayerNodeDesc& LayerDesc)
			: FUAFAnimNode(Context)
		{
			InitializeAs<FTestRootNode>(Context);
			AddChild(MakeAnimNode<FTestLeafNode>(Context));
			AddChild(LayerDesc.CreateInstance(Context));
			SetPostAnimOp(&PostOp);
		}

	private:
		FTestAnimOp PostOp{1};
	};

	// Registers UCurveFloat as a test asset that plays for AssetDuration
	struct FScopedTestAssetRegistration
	{
		explicit FScopedTestAssetRegistration(float AssetDuration)
		{
			RegisteredPath = FUAFAnimNodeFactory::RegisterAsset(UCurveFloat::StaticClass(),
				[AssetDuration](UObject* Object, FUAFAnimGraphUpdateContext& Context) -> FUAFAnimNodePtr
				{
					return MakeAnimNode<FTestTimelineNode>(Context, AssetDuration);
				});
		}

		~FScopedTestAssetRegistration()
		{
			FUAFAnimNodeFactory::UnregisterAsset(RegisteredPath);
		}

		FScopedTestAssetRegistration(const FScopedTestAssetRegistration&) = delete;
		FScopedTestAssetRegistration& operator=(const FScopedTestAssetRegistration&) = delete;

	private:
		FTopLevelAssetPath RegisteredPath;
	};

	// Mirrors UE::UAF::Layering::EUAFOverrideSlotBehavior. That enum lives in UAFLayeringUncookedOnly, which the tests do not link.
	enum class ETestSlotBehavior : uint8
	{
		LayerDriven,
		SlotDriven
	};

	// Updates a layer whose content drives it, built the same way the layer content providers build it.
	// VariablesOwner is null, so every binding uses its constant value.
	struct FLayerHarness
	{
		FUAFDefaultLayerNodeDesc LayerDesc;
		FUAFAnimNodeReferenceCollector GCReferences;
		FUAFAnimNodePtr Root;

		// Copied into the layer content by BuildSlot, tests can change it before. BuildSlot sets the fields that
		// the slot behavior decides.
		FUAFOverrideAssetSlotNodeDesc SlotDesc;

		// Wrap the content when it is built, the same way a provider applies user modifiers
		TArray<TInstancedStruct<FUAFModifierAnimNodeDesc>> ContentModifiers;

		// Resets the layer's blend state before its first update, the way the layer stack re-creates a pruned layer
		bool bResetBlendStateBeforeFirstUpdate = false;

		FLayerHarness()
		{
			LayerDesc.LayerName = "TestLayer";
			LayerDesc.BlendMode = EUAFLayerBlendMode::Blend;
			LayerDesc.LayerProperties.BlendInTime.SetConstantValue(0.2f);
			LayerDesc.LayerProperties.BlendOutTime.SetConstantValue(0.2f);
		}

		~FLayerHarness()
		{
			// Destroying nodes requires a live update context
			if (Root.IsValid())
			{
				FUAFAnimGraphUpdateContext Context(nullptr, nullptr, GCReferences, 0.0f);
				Root = nullptr;
				LayerDesc.Content = FUAFAnimNodeDescEx();
			}
		}

		// Sets up the slot the same way FUAFOverrideAssetSlotProvider does for the given behavior
		void BuildSlot(ETestSlotBehavior Behavior = ETestSlotBehavior::LayerDriven)
		{
			switch (Behavior)
			{
			case ETestSlotBehavior::LayerDriven:
				SlotDesc.bParentControlsFade = true;
				break;
			case ETestSlotBehavior::SlotDriven:
				SlotDesc.bParentControlsFade = false;
				SlotDesc.Fallback = MakeFallback();
				break;
			}
			Build(TInstancedStruct<FUAFAnimNodeDesc>::Make<FUAFOverrideAssetSlotNodeDesc>(SlotDesc));
		}

		static FUAFAnimNodeDescEx MakeFallback()
		{
			return FUAFAnimNodeDescEx::Make(TInstancedStruct<FUAFAnimNodeDesc>::Make<FUAFTestLayerFallbackDesc>(), {});
		}

		void SetRequest(const FUAFOverrideAssetRequest& Request)
		{
			GetLiveContentDesc<FUAFOverrideAssetSlotNodeDesc>().Request.SetConstantValue(FInstancedStruct::Make<FUAFOverrideAssetRequest>(Request));
		}

		void Tick(float DeltaTime = DefaultDeltaTime)
		{
			FUAFAnimGraphUpdateContext Context(nullptr, nullptr, GCReferences, DeltaTime);
			UpdateGraph(Context, *Root);
		}

		void TickFor(float TotalTime)
		{
			const int32 NumTicks = FMath::CeilToInt(TotalTime / DefaultDeltaTime);
			for (int32 TickIndex = 0; TickIndex < NumTicks; ++TickIndex)
			{
				Tick();
			}
		}

		FUAFAnimNode* GetLayerNode() const
		{
			return Root->GetChildAt(1).GetReference();
		}

		IUAFLayerNode* GetLayer() const
		{
			return Cast<IUAFLayerNode>(GetLayerNode());
		}

		// The slot, past any ContentModifiers
		FUAFAnimNode* GetContentNode() const
		{
			FUAFAnimNode* Node = GetLayerNode()->GetChildAt(0).GetReference();
			while (Node != nullptr && Node->IsModifier())
			{
				Node = Node->GetChildAt(0).GetReference();
			}
			return Node;
		}

		// The content's child is the fallback, and not an override or a transition between the two
		bool IsPlayingFallback() const
		{
			FUAFAnimNode* Child = GetContentNode()->GetChildAt(0).GetReference();
			return Child != nullptr && Cast<IUAFAnimNodeTimeline>(Child) == nullptr && Cast<IUAFTransitionNode>(Child) == nullptr;
		}

		// Weight the layer applied on its last update
		float GetLayerWeight() const
		{
			const FUAFAnimOp* BlendOp = GetLayerNode()->GetPostAnimOp();
			const FFloatProperty* AlphaProperty = FindFProperty<FFloatProperty>(FUAFBlendTwoAnimOp::StaticStruct(), TEXT("DesiredInterpolationAlpha"));
			REQUIRE(AlphaProperty != nullptr);
			return AlphaProperty->GetPropertyValue_InContainer(BlendOp);
		}

		// Rotation space the layer gave its blend op on its last update.
		EUAFBlendRotationSpace GetBlendRotationSpace() const
		{
			const FUAFAnimOp* BlendOp = GetLayerNode()->GetPostAnimOp();
			REQUIRE(BlendOp != nullptr);
			const FEnumProperty* RotationSpaceProperty = FindFProperty<FEnumProperty>(BlendOp->GetStruct(), TEXT("RotationSpace"));
			REQUIRE(RotationSpaceProperty != nullptr);
			return static_cast<EUAFBlendRotationSpace>(RotationSpaceProperty->GetUnderlyingProperty()->GetUnsignedIntPropertyValue(
				RotationSpaceProperty->ContainerPtrToValuePtr<void>(BlendOp)));
		}

		static constexpr float DefaultDeltaTime = 1.0f / 60.0f;

	private:
		void Build(const TInstancedStruct<FUAFAnimNodeDesc>& ContentDesc)
		{
			LayerDesc.Content = FUAFAnimNodeDescEx::Make(ContentDesc, ContentModifiers);

			FUAFAnimGraphUpdateContext Context(nullptr, nullptr, GCReferences, DefaultDeltaTime);
			Root = MakeAnimNode<FTestRootNode>(Context, LayerDesc);
			if (bResetBlendStateBeforeFirstUpdate)
			{
				GetLayer()->ResetBlendState();
			}
			UpdateGraph(Context, *Root);
		}

		// The live content node reads its desc from the baked content, past any ContentModifiers
		template<typename DescType>
		DescType& GetLiveContentDesc()
		{
			TInstancedStruct<FUAFAnimNodeDesc>* BakedContent = &const_cast<TInstancedStruct<FUAFAnimNodeDesc>&>(LayerDesc.Content.Get());
			while (FUAFModifierAnimNodeDesc* ModifierDesc = BakedContent->GetMutablePtr<FUAFModifierAnimNodeDesc>())
			{
				BakedContent = &ModifierDesc->Input;
			}
			return BakedContent->GetMutable<DescType>();
		}
	};

	static TInstancedStruct<FUAFTransitionDesc> MakeSimpleTransition(float Duration)
	{
		FUAFSimpleTransitionDesc TransitionDesc;
		TransitionDesc.Duration = Duration;
		return TInstancedStruct<FUAFTransitionDesc>::Make<FUAFSimpleTransitionDesc>(TransitionDesc);
	}

	static UCurveFloat* MakeTestAsset()
	{
		return NewObject<UCurveFloat>(GetTransientPackage(), UCurveFloat::StaticClass(), NAME_None, RF_Transient);
	}

	static FUAFOverrideAssetRequest MakeRequest(UObject* Asset, bool bAutoBlendOut = false)
	{
		FUAFOverrideAssetRequest Request;
		Request.Asset = Asset;
		Request.bAutoBlendOut = bAutoBlendOut;
		return Request;
	}
}

UE::UAF::FUAFAnimNodePtr FUAFTestLayerFallbackDesc::CreateInstance(UE::UAF::FUAFAnimGraphUpdateContext& Context) const
{
	return UE::UAF::MakeAnimNode<UE::UAF::Tests::NodeContentState::FTestLeafNode>(Context);
}

UE::UAF::FUAFAnimNodePtr FUAFTestRebuildInputModifierDesc::CreateInstance(UE::UAF::FUAFAnimGraphUpdateContext& Context) const
{
	return UE::UAF::MakeAnimNode<UE::UAF::Tests::NodeContentState::FTestRebuildInputModifierNode>(Context, *this);
}

using namespace UE::UAF;
using namespace UE::UAF::Layering;
using namespace UE::UAF::Tests::NodeContentState;

TEST_CASE("FUAFLayerNode::NodeContentState.OverrideAssetSlot.LayerDriven.WithoutRequestLayerIsBlendedOutAndKeptAlive", "[UAF][UAFLayering][unit][MustPass]")
{
	// Without a request the slot is empty and the layer is blended out from its first update,
	// but stays alive for a later request
	FScopedTestAssetRegistration Registration(1.0f);
	FLayerHarness Harness;
	Harness.BuildSlot();

	CHECK(Harness.GetLayerWeight() == 0.0f);
	CHECK(Harness.GetLayer()->IsFullyBlendedOut());
	CHECK_FALSE(Harness.GetLayer()->CanBePruned());
	CHECK_FALSE(Harness.GetContentNode()->GetChildAt(0).IsValid());
}

TEST_CASE("FUAFLayerNode::NodeContentState.OverrideAssetSlot.LayerDriven.RequestWithoutBlendInUsesLayerBlendInTime", "[UAF][UAFLayering][unit][MustPass]")
{
	// A request without BlendIn blends the layer in over the layer's blend in time
	FScopedTestAssetRegistration Registration(10.0f);
	FLayerHarness Harness;
	Harness.BuildSlot();

	Harness.SetRequest(MakeRequest(MakeTestAsset()));
	Harness.TickFor(0.1f);

	CHECK(Harness.GetLayerWeight() > 0.3f);
	CHECK(Harness.GetLayerWeight() < 0.7f);

	Harness.TickFor(0.15f);
	CHECK(Harness.GetLayerWeight() == 1.0f);
}

TEST_CASE("FUAFLayerNode::NodeContentState.OverrideAssetSlot.LayerDriven.RequestBlendInTimesLayer", "[UAF][UAFLayering][unit][MustPass]")
{
	// The request's BlendIn times the layer blend in
	FScopedTestAssetRegistration Registration(10.0f);
	FLayerHarness Harness;
	Harness.BuildSlot();

	FUAFOverrideAssetRequest Request = MakeRequest(MakeTestAsset());
	Request.BlendInOverride = MakeSimpleTransition(1.0f);
	Harness.SetRequest(Request);
	Harness.TickFor(0.5f);

	CHECK(Harness.GetLayerWeight() > 0.4f);
	CHECK(Harness.GetLayerWeight() < 0.6f);
}

TEST_CASE("FUAFLayerNode::NodeContentState.OverrideAssetSlot.LayerDriven.StartingFromIdleSnapsSlot", "[UAF][UAFLayering][unit][MustPass]")
{
	// The first override after idle plays without a slot transition, only the layer blends in
	FScopedTestAssetRegistration Registration(10.0f);
	FLayerHarness Harness;
	Harness.BuildSlot();

	FUAFOverrideAssetRequest Request = MakeRequest(MakeTestAsset());
	Request.BlendInOverride = MakeSimpleTransition(1.0f);
	Harness.SetRequest(Request);
	Harness.Tick();

	CHECK(Cast<IUAFAnimNodeTimeline>(Harness.GetContentNode()->GetChildAt(0).GetReference()) != nullptr);
	CHECK(Cast<IUAFTransitionNode>(Harness.GetContentNode()->GetChildAt(0).GetReference()) == nullptr);
}

TEST_CASE("FUAFLayerNode::NodeContentState.OverrideAssetSlot.LayerDriven.NullRequestBlendsLayerOutAndHoldsOverride", "[UAF][UAFLayering][unit][MustPass]")
{
	// A null request blends the layer out over its blend out time while the override keeps playing.
	// The override is released once the layer is blended out, the layer itself stays alive.
	FScopedTestAssetRegistration Registration(10.0f);
	FLayerHarness Harness;
	Harness.BuildSlot();

	Harness.SetRequest(MakeRequest(MakeTestAsset()));
	Harness.TickFor(0.5f);
	REQUIRE(Harness.GetLayerWeight() == 1.0f);

	Harness.SetRequest(MakeRequest(nullptr));
	Harness.TickFor(0.1f);

	CHECK(Harness.GetLayerWeight() > 0.3f);
	CHECK(Harness.GetLayerWeight() < 0.7f);
	CHECK(Cast<IUAFAnimNodeTimeline>(Harness.GetContentNode()->GetChildAt(0).GetReference()) != nullptr);

	Harness.TickFor(0.15f);
	CHECK(Harness.GetLayerWeight() == 0.0f);

	Harness.Tick();
	CHECK_FALSE(Harness.GetContentNode()->GetChildAt(0).IsValid());
	CHECK_FALSE(Harness.GetLayer()->CanBePruned());
}

TEST_CASE("FUAFLayerNode::NodeContentState.OverrideAssetSlot.LayerDriven.RequestBlendOutTimesLayer", "[UAF][UAFLayering][unit][MustPass]")
{
	// The ending override's BlendOut times the layer blend out
	FScopedTestAssetRegistration Registration(10.0f);
	FLayerHarness Harness;
	Harness.BuildSlot();

	FUAFOverrideAssetRequest Request = MakeRequest(MakeTestAsset());
	Request.BlendOutOverride = MakeSimpleTransition(1.0f);
	Harness.SetRequest(Request);
	Harness.TickFor(0.5f);

	Harness.SetRequest(MakeRequest(nullptr));
	Harness.TickFor(0.5f);

	CHECK(Harness.GetLayerWeight() > 0.4f);
	CHECK(Harness.GetLayerWeight() < 0.6f);
}

TEST_CASE("FUAFLayerNode::NodeContentState.OverrideAssetSlot.LayerDriven.AutoBlendOutFinishesAtEndOfAsset", "[UAF][UAFLayering][unit][MustPass]")
{
	// bAutoBlendOut blends the layer out so that it reaches zero at the end of the asset
	FScopedTestAssetRegistration Registration(1.0f);
	FLayerHarness Harness;
	Harness.BuildSlot();

	FUAFOverrideAssetRequest Request = MakeRequest(MakeTestAsset(), /*bAutoBlendOut*/ true);
	Request.BlendOutOverride = MakeSimpleTransition(0.25f);
	Harness.SetRequest(Request);

	Harness.TickFor(0.6f);
	CHECK(Harness.GetLayerWeight() == 1.0f);

	Harness.TickFor(0.45f);
	CHECK(Harness.GetLayerWeight() == 0.0f);
}

TEST_CASE("FUAFLayerNode::NodeContentState.OverrideAssetSlot.LayerDriven.AutoBlendOutWithoutBlendOutUsesLayerBlendOutTime", "[UAF][UAFLayering][unit][MustPass]")
{
	// Without any BlendOut the automatic blend out starts the layer's blend out time before the end of the asset,
	// so the layer still reaches zero at the end of the asset
	FScopedTestAssetRegistration Registration(1.0f);
	FLayerHarness Harness;
	Harness.BuildSlot();

	Harness.SetRequest(MakeRequest(MakeTestAsset(), /*bAutoBlendOut*/ true));

	Harness.TickFor(0.7f);
	CHECK(Harness.GetLayerWeight() == 1.0f);

	Harness.TickFor(0.35f);
	CHECK(Harness.GetLayerWeight() == 0.0f);
}

TEST_CASE("FUAFLayerNode::NodeContentState.OverrideAssetSlot.LayerDriven.NewRequestWhileBlendingOutBlendsBackIn", "[UAF][UAFLayering][unit][MustPass]")
{
	// A request during the blend out blends the layer back in, and the slot transitions from the still visible held override
	FScopedTestAssetRegistration Registration(10.0f);
	FLayerHarness Harness;
	Harness.BuildSlot();

	Harness.SetRequest(MakeRequest(MakeTestAsset()));
	Harness.TickFor(0.5f);
	Harness.SetRequest(MakeRequest(nullptr));
	Harness.TickFor(0.1f);
	const float WeightWhileBlendingOut = Harness.GetLayerWeight();

	Harness.SetRequest(MakeRequest(MakeTestAsset()));
	Harness.Tick();

	CHECK(Harness.GetLayerWeight() > WeightWhileBlendingOut);
	CHECK(Cast<IUAFTransitionNode>(Harness.GetContentNode()->GetChildAt(0).GetReference()) != nullptr);
}

TEST_CASE("FUAFLayerNode::NodeContentState.OverrideAssetSlot.LayerDriven.DisabledLayerCanBePruned", "[UAF][UAFLayering][unit][MustPass]")
{
	// A layer disabled by LayerEnabled can be pruned, unlike one suspended by its content
	FScopedTestAssetRegistration Registration(10.0f);
	FLayerHarness Harness;
	Harness.BuildSlot();

	Harness.SetRequest(MakeRequest(MakeTestAsset()));
	Harness.TickFor(0.5f);

	Harness.LayerDesc.LayerProperties.LayerEnabled.SetConstantValue(false);
	Harness.TickFor(0.3f);

	CHECK(Harness.GetLayerWeight() == 0.0f);
	CHECK(Harness.GetLayer()->CanBePruned());
}

TEST_CASE("FUAFLayerNode::NodeContentState.OverrideAssetSlot.LayerDriven.DisablingLayerWhileHoldingReleasesAndPrunes", "[UAF][UAFLayering][unit][MustPass]")
{
	// Disabling the layer while the slot holds an ending override still releases the override once blended out,
	// and the layer can then be pruned, as LayerEnabled and not the content disables it
	FScopedTestAssetRegistration Registration(10.0f);
	FLayerHarness Harness;
	Harness.BuildSlot();

	Harness.SetRequest(MakeRequest(MakeTestAsset()));
	Harness.TickFor(0.5f);
	Harness.SetRequest(MakeRequest(nullptr));
	Harness.TickFor(0.05f);
	REQUIRE(Harness.GetContentNode()->GetChildAt(0).IsValid());

	Harness.LayerDesc.LayerProperties.LayerEnabled.SetConstantValue(false);
	Harness.TickFor(0.3f);

	CHECK(Harness.GetLayerWeight() == 0.0f);
	CHECK_FALSE(Harness.GetContentNode()->GetChildAt(0).IsValid());
	CHECK(Harness.GetLayer()->CanBePruned());
}

TEST_CASE("FUAFLayerNode::NodeContentState.OverrideAssetSlot.LayerDriven.LayerBlendOutTimeReplacesDefaultBlendOut", "[UAF][UAFLayering][unit][MustPass]")
{
	// Without a BlendOut on the request, the layer's blend out time and not the slot's DefaultBlendOut times the
	// automatic blend out, so the layer still reaches zero at the end of the asset
	FScopedTestAssetRegistration Registration(1.0f);
	FLayerHarness Harness;
	Harness.SlotDesc.DefaultBlendOut = MakeSimpleTransition(0.5f);
	Harness.BuildSlot();

	Harness.SetRequest(MakeRequest(MakeTestAsset(), /*bAutoBlendOut*/ true));

	Harness.TickFor(0.7f);
	CHECK(Harness.GetLayerWeight() == 1.0f);

	Harness.TickFor(0.35f);
	CHECK(Harness.GetLayerWeight() == 0.0f);
}

TEST_CASE("FUAFLayerNode::NodeContentState.OverrideAssetSlot.LayerDriven.BlendBetweenRequestsUsesDefaultBlendIn", "[UAF][UAFLayering][unit][MustPass]")
{
	// Without a BlendIn on the request, the slot blends between two overrides with its DefaultBlendIn and not
	// the layer's blend in time, which only times the layer blend in from nothing
	FScopedTestAssetRegistration Registration(10.0f);
	FLayerHarness Harness;
	Harness.LayerDesc.LayerProperties.BlendInTime.SetConstantValue(0.1f);
	Harness.SlotDesc.DefaultBlendIn = MakeSimpleTransition(1.0f);
	Harness.BuildSlot();

	Harness.SetRequest(MakeRequest(MakeTestAsset()));
	Harness.TickFor(0.2f);
	REQUIRE(Harness.GetLayerWeight() == 1.0f);

	Harness.SetRequest(MakeRequest(MakeTestAsset()));
	Harness.TickFor(0.5f);
	CHECK(Cast<IUAFTransitionNode>(Harness.GetContentNode()->GetChildAt(0).GetReference()) != nullptr);

	Harness.TickFor(0.6f);
	CHECK(Cast<IUAFTransitionNode>(Harness.GetContentNode()->GetChildAt(0).GetReference()) == nullptr);
}

TEST_CASE("FUAFLayerNode::NodeContentState.OverrideAssetSlot.LayerDriven.ReCreatedLayerWithoutRequestStaysBlendedOut", "[UAF][UAFLayering][unit][MustPass]")
{
	// A layer the stack re-creates without a request stays at zero instead of blending in over the empty slot,
	// and a later request still blends it in over the layer's blend in time
	FScopedTestAssetRegistration Registration(10.0f);
	FLayerHarness Harness;
	Harness.bResetBlendStateBeforeFirstUpdate = true;
	Harness.BuildSlot();

	CHECK(Harness.GetLayerWeight() == 0.0f);

	Harness.TickFor(0.3f);
	CHECK(Harness.GetLayerWeight() == 0.0f);
	CHECK(Harness.GetLayer()->IsFullyBlendedOut());
	CHECK_FALSE(Harness.GetLayer()->CanBePruned());

	Harness.SetRequest(MakeRequest(MakeTestAsset()));
	Harness.TickFor(0.1f);
	CHECK(Harness.GetLayerWeight() > 0.3f);
	CHECK(Harness.GetLayerWeight() < 0.7f);
}

TEST_CASE("FUAFLayerNode::NodeContentState.OverrideAssetSlot.LayerDriven.ReCreatedLayerWithRequestBlendsIn", "[UAF][UAFLayering][unit][MustPass]")
{
	// A layer the stack re-creates while a request plays blends in over the layer's blend in time
	FScopedTestAssetRegistration Registration(10.0f);
	FLayerHarness Harness;
	Harness.bResetBlendStateBeforeFirstUpdate = true;
	Harness.SlotDesc.Request.SetConstantValue(FInstancedStruct::Make<FUAFOverrideAssetRequest>(MakeRequest(MakeTestAsset())));
	Harness.BuildSlot();

	CHECK(Harness.GetLayerWeight() > 0.0f);
	CHECK(Harness.GetLayerWeight() < 0.3f);

	Harness.TickFor(0.25f);
	CHECK(Harness.GetLayerWeight() == 1.0f);
}

TEST_CASE("FUAFLayerNode::NodeContentState.OverrideAssetSlot.LayerDriven.IgnoresFallback", "[UAF][UAFLayering][unit][MustPass]")
{
	// A layer driven slot never plays the fallback, even if its desc has one: it starts empty and the layer hides it.
	// The provider leaves the fallback unset for this behavior.
	FScopedTestAssetRegistration Registration(10.0f);
	FLayerHarness Harness;
	Harness.SlotDesc.Fallback = FLayerHarness::MakeFallback();
	Harness.BuildSlot(ETestSlotBehavior::LayerDriven);

	CHECK(Cast<IUAFNodeContentState>(Harness.GetContentNode()) != nullptr);
	CHECK_FALSE(Harness.GetContentNode()->GetChildAt(0).IsValid());
	CHECK(Harness.GetLayerWeight() == 0.0f);
}

TEST_CASE("FUAFLayerNode::NodeContentState.OverrideAssetSlot.SlotDriven.WithoutRequestPlaysFallbackAtFullLayerWeight", "[UAF][UAFLayering][unit][MustPass]")
{
	// A slot driven slot exposes no content state, so only LayerEnabled drives the layer and the slot plays its fallback
	FScopedTestAssetRegistration Registration(10.0f);
	FLayerHarness Harness;
	Harness.BuildSlot(ETestSlotBehavior::SlotDriven);

	Harness.TickFor(0.3f);

	CHECK(Cast<IUAFNodeContentState>(Harness.GetContentNode()) == nullptr);
	CHECK(Harness.GetLayerWeight() == 1.0f);
	CHECK(Harness.IsPlayingFallback());
	CHECK_FALSE(Harness.GetLayer()->IsFullyBlendedOut());
	CHECK_FALSE(Harness.GetLayer()->CanBePruned());
}

TEST_CASE("FUAFLayerNode::NodeContentState.OverrideAssetSlot.SlotDriven.RequestBlendsInFromFallbackWithDefaultBlendIn", "[UAF][UAFLayering][unit][MustPass]")
{
	// A request blends in within the slot over its DefaultBlendIn, the layer stays at full weight throughout
	FScopedTestAssetRegistration Registration(10.0f);
	FLayerHarness Harness;
	Harness.SlotDesc.DefaultBlendIn = MakeSimpleTransition(0.5f);
	Harness.BuildSlot(ETestSlotBehavior::SlotDriven);

	// A new layer blends in over its blend in time first
	Harness.TickFor(0.3f);
	REQUIRE(Harness.GetLayerWeight() == 1.0f);

	Harness.SetRequest(MakeRequest(MakeTestAsset()));
	Harness.Tick();
	CHECK(Harness.GetLayerWeight() == 1.0f);
	CHECK(Cast<IUAFTransitionNode>(Harness.GetContentNode()->GetChildAt(0).GetReference()) != nullptr);

	Harness.TickFor(0.25f);
	CHECK(Harness.GetLayerWeight() == 1.0f);
	CHECK(Cast<IUAFTransitionNode>(Harness.GetContentNode()->GetChildAt(0).GetReference()) != nullptr);

	Harness.TickFor(0.35f);
	CHECK(Harness.GetLayerWeight() == 1.0f);
	CHECK(Cast<IUAFAnimNodeTimeline>(Harness.GetContentNode()->GetChildAt(0).GetReference()) != nullptr);
}

TEST_CASE("FUAFLayerNode::NodeContentState.OverrideAssetSlot.SlotDriven.NullRequestBlendsToFallbackWithDefaultBlendOut", "[UAF][UAFLayering][unit][MustPass]")
{
	// A null request blends the slot back to its fallback over DefaultBlendOut, and the layer neither blends out nor
	// gets pruned
	FScopedTestAssetRegistration Registration(10.0f);
	FLayerHarness Harness;
	Harness.SlotDesc.DefaultBlendIn = MakeSimpleTransition(0.1f);
	Harness.SlotDesc.DefaultBlendOut = MakeSimpleTransition(0.5f);
	Harness.BuildSlot(ETestSlotBehavior::SlotDriven);

	Harness.SetRequest(MakeRequest(MakeTestAsset()));
	Harness.TickFor(0.3f);
	REQUIRE(Cast<IUAFAnimNodeTimeline>(Harness.GetContentNode()->GetChildAt(0).GetReference()) != nullptr);

	Harness.SetRequest(MakeRequest(nullptr));
	Harness.TickFor(0.25f);
	CHECK(Harness.GetLayerWeight() == 1.0f);
	CHECK(Cast<IUAFTransitionNode>(Harness.GetContentNode()->GetChildAt(0).GetReference()) != nullptr);

	Harness.TickFor(0.35f);
	CHECK(Harness.GetLayerWeight() == 1.0f);
	CHECK(Harness.IsPlayingFallback());
	CHECK_FALSE(Harness.GetLayer()->CanBePruned());
}

TEST_CASE("FUAFLayerNode::NodeContentState.OverrideAssetSlot.SlotDriven.AutoBlendOutUsesDefaultBlendOutNotLayerBlendOutTime", "[UAF][UAFLayering][unit][MustPass]")
{
	// Without a layer driving the slot, DefaultBlendOut and not the layer's blend out time times the automatic
	// blend out, so it starts DefaultBlendOut before the end of the asset and ends on the fallback
	FScopedTestAssetRegistration Registration(1.0f);
	FLayerHarness Harness;
	Harness.SlotDesc.DefaultBlendIn = MakeSimpleTransition(0.1f);
	Harness.SlotDesc.DefaultBlendOut = MakeSimpleTransition(0.5f);
	Harness.BuildSlot(ETestSlotBehavior::SlotDriven);

	Harness.SetRequest(MakeRequest(MakeTestAsset(), /*bAutoBlendOut*/ true));
	Harness.TickFor(0.3f);
	REQUIRE(Cast<IUAFAnimNodeTimeline>(Harness.GetContentNode()->GetChildAt(0).GetReference()) != nullptr);

	// The layer's 0.2s blend out time would not have started the blend out yet
	Harness.TickFor(0.3f);
	CHECK(Harness.GetLayerWeight() == 1.0f);
	CHECK(Cast<IUAFTransitionNode>(Harness.GetContentNode()->GetChildAt(0).GetReference()) != nullptr);

	Harness.TickFor(0.5f);
	CHECK(Harness.GetLayerWeight() == 1.0f);
	CHECK(Harness.IsPlayingFallback());
}

TEST_CASE("FUAFLayerNode::NodeContentState.OverrideAssetSlot.SlotDriven.AutoBlendOutWithoutDefaultBlendOutEndsWithAsset", "[UAF][UAFLayering][unit][MustPass]")
{
	// Data without a DefaultBlendOut blends out with the default transition. Its duration still times the automatic
	// blend out, so the slot reaches the fallback at the end of the asset and not one blend later.
	FScopedTestAssetRegistration Registration(1.0f);
	FLayerHarness Harness;
	Harness.SlotDesc.DefaultBlendIn = MakeSimpleTransition(0.05f);
	Harness.SlotDesc.DefaultBlendOut.Reset();
	Harness.BuildSlot(ETestSlotBehavior::SlotDriven);
	REQUIRE(DefaultTransitionDuration == 0.1f);

	Harness.SetRequest(MakeRequest(MakeTestAsset(), /*bAutoBlendOut*/ true));
	Harness.TickFor(0.8f);
	REQUIRE(Cast<IUAFAnimNodeTimeline>(Harness.GetContentNode()->GetChildAt(0).GetReference()) != nullptr);

	Harness.TickFor(0.15f);
	CHECK(Cast<IUAFTransitionNode>(Harness.GetContentNode()->GetChildAt(0).GetReference()) != nullptr);

	Harness.TickFor(0.15f);
	CHECK(Harness.IsPlayingFallback());
}

TEST_CASE("FUAFLayerNode::NodeContentState.OverrideAssetSlot.SlotDriven.RequestBlendOutTimesSlotBlend", "[UAF][UAFLayering][unit][MustPass]")
{
	// The ending override's BlendOut wins over DefaultBlendOut for the slot's blend to the fallback
	FScopedTestAssetRegistration Registration(10.0f);
	FLayerHarness Harness;
	Harness.SlotDesc.DefaultBlendIn = MakeSimpleTransition(0.1f);
	Harness.SlotDesc.DefaultBlendOut = MakeSimpleTransition(0.1f);
	Harness.BuildSlot(ETestSlotBehavior::SlotDriven);

	FUAFOverrideAssetRequest Request = MakeRequest(MakeTestAsset());
	Request.BlendOutOverride = MakeSimpleTransition(1.0f);
	Harness.SetRequest(Request);
	Harness.TickFor(0.3f);

	Harness.SetRequest(MakeRequest(nullptr));
	Harness.TickFor(0.5f);
	CHECK(Harness.GetLayerWeight() == 1.0f);
	CHECK(Cast<IUAFTransitionNode>(Harness.GetContentNode()->GetChildAt(0).GetReference()) != nullptr);

	Harness.TickFor(0.6f);
	CHECK(Harness.IsPlayingFallback());
}

TEST_CASE("FUAFLayerNode::NodeContentState.OverrideAssetSlot.SlotDriven.DisabledLayerCanBePruned", "[UAF][UAFLayering][unit][MustPass]")
{
	// LayerEnabled still blends a slot driven layer out over the layer's blend out time, and it can then be pruned
	FScopedTestAssetRegistration Registration(10.0f);
	FLayerHarness Harness;
	Harness.BuildSlot(ETestSlotBehavior::SlotDriven);

	Harness.SetRequest(MakeRequest(MakeTestAsset()));
	Harness.TickFor(0.5f);
	REQUIRE(Harness.GetLayerWeight() == 1.0f);

	Harness.LayerDesc.LayerProperties.LayerEnabled.SetConstantValue(false);
	Harness.TickFor(0.1f);
	CHECK(Harness.GetLayerWeight() > 0.3f);
	CHECK(Harness.GetLayerWeight() < 0.7f);

	Harness.TickFor(0.2f);
	CHECK(Harness.GetLayerWeight() == 0.0f);
	CHECK(Harness.GetLayer()->CanBePruned());
}

TEST_CASE("FUAFLayerNode::NodeContentState.OverrideAssetSlot.LayerDriven.ContentWrappedInModifierDrivesLayer", "[UAF][UAFLayering][unit][MustPass]")
{
	// The layer finds the content's state past the modifiers wrapping the content
	FScopedTestAssetRegistration Registration(10.0f);
	FLayerHarness Harness;
	Harness.ContentModifiers.Add(TInstancedStruct<FUAFModifierAnimNodeDesc>::Make<FUAFScalePlayRateNodeDesc>());
	Harness.BuildSlot();
	REQUIRE(Harness.GetLayerNode()->GetChildAt(0)->IsModifier());

	CHECK(Harness.GetLayerWeight() == 0.0f);
	CHECK_FALSE(Harness.GetLayer()->CanBePruned());

	Harness.SetRequest(MakeRequest(MakeTestAsset()));
	Harness.TickFor(0.3f);
	CHECK(Harness.GetLayerWeight() == 1.0f);
}

TEST_CASE("FUAFLayerNode::NodeContentState.OverrideAssetSlot.LayerDriven.RebuiltContentDrivesLayer", "[UAF][UAFLayering][unit][MustPass]")
{
	// A modifier in the content can replace the node that exposes the content state.
	// A Modifier Tree node does this when it swaps its tree.
	// The layer must follow the new node.
	FScopedTestAssetRegistration Registration(10.0f);
	FLayerHarness Harness;
	Harness.ContentModifiers.Add(TInstancedStruct<FUAFModifierAnimNodeDesc>::Make<FUAFTestRebuildInputModifierDesc>());
	Harness.BuildSlot();

	Harness.SetRequest(MakeRequest(MakeTestAsset()));
	Harness.TickFor(0.5f);
	REQUIRE(Harness.GetLayerWeight() == 1.0f);

	const FUAFAnimNode* OldContent = Harness.GetContentNode();
	FTestRebuildInputModifierNode* Modifier = static_cast<FTestRebuildInputModifierNode*>(Harness.GetLayerNode()->GetChildAt(0).GetReference());
	Modifier->bRebuildInputOnNextUpdate = true;
	Harness.Tick();
	REQUIRE(Harness.GetContentNode() != OldContent);

	// Only the new slot sees the end of the request.
	// The old slot does not update after the rebuild and stays active, so a layer that reads the old slot never blends out.
	Harness.SetRequest(MakeRequest(nullptr));
	Harness.TickFor(0.25f);
	CHECK(Harness.GetLayerWeight() == 0.0f);
}

TEST_CASE("FUAFLayerNode::NodeContentState.OverrideAssetSlot.LayerDriven.ContentWithoutStateClearsSuspension", "[UAF][UAFLayering][unit][MustPass]")
{
	// A modifier in the content can replace the node that exposes the content state with a node that exposes none.
	// The old node requested a suspension, and that suspension must end with the old node.
	FScopedTestAssetRegistration Registration(10.0f);
	const FUAFTestLayerFallbackDesc ReplacementDesc;
	FLayerHarness Harness;
	Harness.ContentModifiers.Add(TInstancedStruct<FUAFModifierAnimNodeDesc>::Make<FUAFTestRebuildInputModifierDesc>());
	Harness.BuildSlot();

	// Without a request, the slot suspends the layer.
	REQUIRE(Harness.GetLayerWeight() == 0.0f);
	REQUIRE_FALSE(Harness.GetLayer()->CanBePruned());

	FTestRebuildInputModifierNode* Modifier = static_cast<FTestRebuildInputModifierNode*>(Harness.GetLayerNode()->GetChildAt(0).GetReference());
	Modifier->ReplacementInputDesc = &ReplacementDesc;
	Modifier->bRebuildInputOnNextUpdate = true;
	Harness.Tick();
	REQUIRE(Cast<IUAFNodeContentState>(Harness.GetContentNode()) == nullptr);

	// Content without a content state does not suspend the layer, so the layer blends in over its blend in time.
	Harness.TickFor(0.1f);
	CHECK(Harness.GetLayerWeight() > 0.3f);
	CHECK(Harness.GetLayerWeight() < 0.7f);

	Harness.TickFor(0.15f);
	CHECK(Harness.GetLayerWeight() == 1.0f);
}

TEST_CASE("FUAFDefaultLayerNodeDesc::CreateInstance.CacheOnlyLayerHasLayerNode", "[UAF][UAFLayering][unit][MustPass]")
{
	// Cache only layers get a layer node that applies no blend
	FUAFDefaultLayerNodeDesc LayerDesc;
	LayerDesc.BlendMode = EUAFLayerBlendMode::CacheOnly;
	LayerDesc.Content = FUAFAnimNodeDescEx::Make(TInstancedStruct<FUAFAnimNodeDesc>::Make<FUAFOverrideAssetSlotNodeDesc>(), {});

	FUAFAnimNodeReferenceCollector GCReferences;
	FUAFAnimGraphUpdateContext Context(nullptr, nullptr, GCReferences, FLayerHarness::DefaultDeltaTime);
	FUAFAnimNodePtr LayerNode = LayerDesc.CreateInstance(Context);

	CHECK(Cast<IUAFLayerNode>(LayerNode.GetReference()) != nullptr);
	CHECK(LayerNode->GetPostAnimOp() == nullptr);

	LayerNode = nullptr;
}

TEST_CASE("FUAFLayerNode::NodeContentState.CacheOnlyLayer.DisabledLayerCanBePruned", "[UAF][UAFLayering][unit][MustPass]")
{
	// A disabled cache only layer blends out and can then be pruned, after which it no longer writes its cache.
	// Readers of that cache get the reference pose unless something else writes it.
	FScopedTestAssetRegistration Registration(10.0f);
	FLayerHarness Harness;
	Harness.LayerDesc.BlendMode = EUAFLayerBlendMode::CacheOnly;

	FUAFWritePoseToCacheNodeDesc WriteToCacheDesc;
	WriteToCacheDesc.CachedPoseName.SetConstantValue("TestCachedPose");
	WriteToCacheDesc.bAutoPushCachedPoseReference = false;
	Harness.ContentModifiers.Add(TInstancedStruct<FUAFModifierAnimNodeDesc>::Make<FUAFWritePoseToCacheNodeDesc>(WriteToCacheDesc));
	Harness.BuildSlot(ETestSlotBehavior::SlotDriven);

	Harness.TickFor(0.3f);
	REQUIRE_FALSE(Harness.GetLayer()->IsFullyBlendedOut());

	Harness.LayerDesc.LayerProperties.LayerEnabled.SetConstantValue(false);
	Harness.TickFor(0.3f);

	CHECK(Harness.GetLayer()->IsFullyBlendedOut());
	CHECK(Harness.GetLayer()->CanBePruned());
}

TEST_CASE("FUAFLayerNode::BlendRotationSpace.BlendLayerForwardsItsRotationSpace", "[UAF][UAFLayering][unit][MustPass]")
{
	FLayerHarness Harness;
	Harness.LayerDesc.LayerProperties.BlendRotationSpace = FBindableEnum(EUAFBlendRotationSpace::Mesh);

	// A blend mask makes the layer use the per value blend op.
	TStrongObjectPtr<UUAFSkeletonBlendMask> BlendMask;
	const UScriptStruct* ExpectedOp = nullptr;
	SECTION("Without a blend mask")
	{
		ExpectedOp = FUAFBlendTwoAnimOp::StaticStruct();
	}

	SECTION("With a blend mask")
	{
		BlendMask.Reset(NewObject<UUAFSkeletonBlendMask>(GetTransientPackage(), NAME_None, RF_Transient));
		Harness.LayerDesc.LayerProperties.BlendMask.SetConstantValue(BlendMask.Get());
		ExpectedOp = FUAFBlendTwoPerValueAnimOp::StaticStruct();
	}

	Harness.BuildSlot();
	REQUIRE(Harness.GetLayerNode()->GetPostAnimOp() != nullptr);
	CHECK(Harness.GetLayerNode()->GetPostAnimOp()->GetStruct() == ExpectedOp);
	CHECK(Harness.GetBlendRotationSpace() == EUAFBlendRotationSpace::Mesh);
}

TEST_CASE("FUAFLayerNode::BlendRotationSpace.DefaultsToAuto", "[UAF][UAFLayering][unit][MustPass]")
{
	FLayerHarness Harness;
	Harness.BuildSlot();
	CHECK(Harness.GetBlendRotationSpace() == EUAFBlendRotationSpace::Auto);
}

TEST_CASE("FUAFLayerNode::BlendRotationSpace.FollowsChangesBetweenUpdates", "[UAF][UAFLayering][unit][MustPass]")
{
	// The layer reads the rotation space on every update, so a bound value takes effect on the next update.
	FLayerHarness Harness;
	Harness.LayerDesc.LayerProperties.BlendRotationSpace = FBindableEnum(EUAFBlendRotationSpace::Mesh);
	Harness.BuildSlot();
	CHECK(Harness.GetBlendRotationSpace() == EUAFBlendRotationSpace::Mesh);

	Harness.LayerDesc.LayerProperties.BlendRotationSpace = FBindableEnum(EUAFBlendRotationSpace::Local);
	Harness.Tick();
	CHECK(Harness.GetBlendRotationSpace() == EUAFBlendRotationSpace::Local);

	Harness.LayerDesc.LayerProperties.BlendRotationSpace = FBindableEnum(EUAFBlendRotationSpace::Auto);
	Harness.Tick();
	CHECK(Harness.GetBlendRotationSpace() == EUAFBlendRotationSpace::Auto);
}
