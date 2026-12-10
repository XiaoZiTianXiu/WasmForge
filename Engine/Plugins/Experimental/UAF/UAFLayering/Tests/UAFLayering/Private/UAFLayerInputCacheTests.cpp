// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "TestHarness.h"

#include "UAFLayerInputCacheTests.h"
#include "Animation/Skeleton.h"
#include "AnimNodes/UAFCacheLayerInputNode.h"
#include "AnimNodes/UAFLayerAnimNode.h"
#include "AnimNodes/UAFLayerStackAnimNode.h"
#include "AnimNodes/UAFReadCachedLayerInputNode.h"
#include "EngineLogs.h"
#include "Misc/CString.h"
#include "Misc/MemStack.h"
#include "ReferenceSkeleton.h"
#include "StructUtils/InstancedStruct.h"
#include "TestMacros/Assertions.h"
#include "Tests/EnsureScope.h"
#include "Tests/WarnFilterScope.h"
#include "UAF/AbstractSkeleton/AbstractSkeletonLabelBinding.h"
#include "UAF/AbstractSkeleton/AbstractSkeletonSetBinding.h"
#include "UAF/AnimNodeCore/UAFAnimNode.h"
#include "UAF/AnimNodeCore/UAFAnimNodeReferenceCollector.h"
#include "UAF/AnimNodeCore/UAFAnimNodeUpdate.h"
#include "UAF/AnimNodeCore/UAFModifierAnimNode.h"
#include "UAF/AnimOpCore/UAFAnimOp.h"
#include "UAF/AnimOpCore/UAFAnimOpValueEvaluator.h"
#include "UAF/ValueRuntime/PoseValueBundle.h"
#include "UAFLayerStack.h"
#include "UObject/Package.h"
#include "UObject/StrongObjectPtr.h"

#include <catch2/catch_test_macros.hpp>

namespace UE::UAF::Tests::LayerInputCache
{
	using namespace UE::UAF::Layering;

	// A pose a reader pushed, compared by address with the poses the markers pushed
	struct FReadPose
	{
		const void* Pose = nullptr;
		bool bIsReferencePose = false;
	};

	// What the test nodes saw during the last evaluation, keyed by MarkerId and RecordId.
	// Each key holds one entry per node instance, in evaluation order.
	struct FRecordedPoses
	{
		TMap<int32, TArray<const void*>> Markers;
		TMap<int32, TArray<FReadPose>> Reads;

		void Reset()
		{
			Markers.Reset();
			Reads.Reset();
		}
	};

	static FRecordedPoses GRecordedPoses;

	struct FTestPushMarkerOp : public FUAFAnimOp
	{
		UAF_DECLARE_ANIMOP(FTestPushMarkerOp)

		FTestPushMarkerOp()
			: FUAFAnimOp(0, 1)
		{
			InitializeAs<FTestPushMarkerOp>();
		}

		virtual void EvaluateValues(FUAFAnimOpValueEvaluator& Evaluator) override
		{
			FPoseValueBundleStack Bundle(Evaluator.GetActiveNamedSet());
			Bundle.InitPoseWithValueSpace(FValueSpace(EValueSpaceType::Local));
			Evaluator.GetEvaluationStack().Push(FPoseValueBundleCoWRef::MakeFrom(MoveTemp(Bundle)));
			GRecordedPoses.Markers.FindOrAdd(MarkerId).Add(&Evaluator.GetEvaluationStack().Peek()->Get());
		}

		int32 MarkerId = 0;
	};

	// Records the pose on top of the stack and leaves it there
	struct FTestRecordPoseOp : public FUAFAnimOp
	{
		UAF_DECLARE_ANIMOP(FTestRecordPoseOp)

		FTestRecordPoseOp()
			: FUAFAnimOp(1, 1)
		{
			InitializeAs<FTestRecordPoseOp>();
		}

		virtual void EvaluateValues(FUAFAnimOpValueEvaluator& Evaluator) override
		{
			const FPoseValueBundleCoWRef* Top = Evaluator.GetEvaluationStack().Peek();
			GRecordedPoses.Reads.FindOrAdd(RecordId).Add({ &Top->Get(), Top->Get().IsEmpty() });
		}

		int32 RecordId = 0;
	};

	// Keeps the first of the two poses on top of the stack
	struct FTestKeepFirstOp : public FUAFAnimOp
	{
		UAF_DECLARE_ANIMOP(FTestKeepFirstOp)

		FTestKeepFirstOp()
			: FUAFAnimOp(2, 1)
		{
			InitializeAs<FTestKeepFirstOp>();
		}

		virtual void EvaluateValues(FUAFAnimOpValueEvaluator& Evaluator) override
		{
			FPoseValueBundleCoWRef Second = Evaluator.GetEvaluationStack().Pop();
		}
	};

	class FTestMarkerPoseNode : public FUAFAnimNode
	{
	public:
		FTestMarkerPoseNode(FUAFAnimGraphUpdateContext& Context, const FUAFTestMarkerPoseNodeDesc& Desc)
			: FUAFAnimNode(Context)
		{
			InitializeAs<FTestMarkerPoseNode>(Context);
			PushOp.MarkerId = Desc.MarkerId;
			SetPostAnimOp(&PushOp);
		}

	private:
		FTestPushMarkerOp PushOp;
	};

	class FTestRecordPoseNode : public FUAFModifierAnimNode
	{
	public:
		FTestRecordPoseNode(FUAFAnimGraphUpdateContext& Context, const FUAFTestRecordPoseNodeDesc& Desc)
			: FUAFModifierAnimNode(Context)
		{
			InitializeAs<FTestRecordPoseNode>(Context);
			InitializeModifier(Context, Desc);
			RecordOp.RecordId = Desc.RecordId;
			SetPostAnimOp(&RecordOp);
		}

	private:
		FTestRecordPoseOp RecordOp;
	};

	class FTestTwoChildNode : public FUAFAnimNode
	{
	public:
		FTestTwoChildNode(FUAFAnimGraphUpdateContext& Context, const FUAFTestTwoChildNodeDesc& Desc)
			: FUAFAnimNode(Context)
		{
			InitializeAs<FTestTwoChildNode>(Context);
			AddChild(Desc.First.Get()->CreateInstance(Context));
			AddChild(Desc.Second.Get()->CreateInstance(Context));
			SetPostAnimOp(&KeepFirstOp);
		}

	private:
		FTestKeepFirstOp KeepFirstOp;
	};

	// Keeps the LogAnimation messages containing the given text out of the log while in scope, expected ones would fail the Horde job
	// Every other message still reaches the log
	struct FScopedExpectedAnimationLog
	{
		explicit FScopedExpectedAnimationLog(const TCHAR* ExpectedText)
			: WarnFilterScope([ExpectedText](const TCHAR* Message, ELogVerbosity::Type Verbosity, const FName& Category)
			{
				return Category == LogAnimation.GetCategoryName() && FCString::Strstr(Message, ExpectedText) != nullptr;
			})
		{
		}

	private:
		FWarnFilterScope WarnFilterScope;
	};

	static FUAFAnimNodeDescEx MakeMarker(int32 MarkerId)
	{
		FUAFTestMarkerPoseNodeDesc Desc;
		Desc.MarkerId = MarkerId;
		return FUAFAnimNodeDescEx::Make(TInstancedStruct<FUAFAnimNodeDesc>::Make<FUAFTestMarkerPoseNodeDesc>(Desc), {});
	}

	// A reader of the cached input of LayerIndex, recorded under RecordId
	static FUAFAnimNodeDescEx MakeRecordedRead(int32 LayerIndex, int32 RecordId)
	{
		FUAFReadCachedLayerInputNodeDesc ReadDesc;
		ReadDesc.LayerIndex = LayerIndex;

		FUAFTestRecordPoseNodeDesc RecordDesc;
		RecordDesc.RecordId = RecordId;

		return FUAFAnimNodeDescEx::Make(TInstancedStruct<FUAFAnimNodeDesc>::Make<FUAFReadCachedLayerInputNodeDesc>(ReadDesc),
			{ TInstancedStruct<FUAFModifierAnimNodeDesc>::Make<FUAFTestRecordPoseNodeDesc>(RecordDesc) });
	}

	static FUAFAnimNodeDescEx MakeTwoChild(const FUAFAnimNodeDescEx& First, const FUAFAnimNodeDescEx& Second)
	{
		FUAFTestTwoChildNodeDesc Desc;
		Desc.First = First;
		Desc.Second = Second;
		return FUAFAnimNodeDescEx::Make(TInstancedStruct<FUAFAnimNodeDesc>::Make<FUAFTestTwoChildNodeDesc>(Desc), {});
	}

	// Layer content wrapped by the cache node, the same way FUAFLayerContentProviderWithInput builds it
	static FUAFAnimNodeDescEx MakeLayerContent(const FUAFAnimNodeDescEx& First, const FUAFAnimNodeDescEx& Second, int32 LayerIndex)
	{
		FUAFTestTwoChildNodeDesc ContentDesc;
		ContentDesc.First = First;
		ContentDesc.Second = Second;

		FUAFCacheLayerInputNodeDesc CacheDesc;
		CacheDesc.LayerIndex = LayerIndex;

		return FUAFAnimNodeDescEx::Make(TInstancedStruct<FUAFAnimNodeDesc>::Make<FUAFTestTwoChildNodeDesc>(ContentDesc),
			{ TInstancedStruct<FUAFModifierAnimNodeDesc>::Make<FUAFCacheLayerInputNodeDesc>(CacheDesc) });
	}

	// Updates a graph of layer stacks and evaluates the AnimOps it queues against a one bone skeleton.
	// VariablesOwner is null, so every binding uses its constant value.
	struct FLayerStackHarness
	{
		FUAFAnimNodeReferenceCollector GCReferences;
		TArray<TStrongObjectPtr<UUAFLayerStack>> LayerStacks;
		FUAFAnimNodeDescEx RootDesc;
		FUAFAnimNodePtr Root;

		TStrongObjectPtr<USkeleton> Skeleton;
		TStrongObjectPtr<UAbstractSkeletonSetBinding> SetBinding;
		TStrongObjectPtr<UAbstractSkeletonLabelBinding> LabelBinding;

		static constexpr float DefaultDeltaTime = 1.0f / 60.0f;

		FLayerStackHarness()
		{
			Skeleton.Reset(NewObject<USkeleton>(GetTransientPackage(), NAME_None, RF_Transient));
			{
				FReferenceSkeletonModifier Modifier(Skeleton.Get());
				Modifier.Add(FMeshBoneInfo(TEXT("Root"), TEXT("Root"), INDEX_NONE), FTransform::Identity);
			}

			SetBinding.Reset(NewObject<UAbstractSkeletonSetBinding>(GetTransientPackage(), NAME_None, RF_Transient));
			SetBinding->SetSkeleton(Skeleton.Get());
			LabelBinding.Reset(NewObject<UAbstractSkeletonLabelBinding>(GetTransientPackage(), NAME_None, RF_Transient));
		}

		~FLayerStackHarness()
		{
			// Destroying nodes requires a live update context
			if (Root.IsValid())
			{
				FUAFAnimGraphUpdateContext Context(nullptr, nullptr, GCReferences, 0.0f);
				Root = nullptr;
			}
		}

		// A layer stack whose base pushes BaseMarkerId, with one blend layer per entry of LayerContents
		FUAFAnimNodeDescEx MakeLayerStack(int32 BaseMarkerId, const TArray<FUAFAnimNodeDescEx>& LayerContents)
		{
			return MakeLayerStackWithBase(MakeMarker(BaseMarkerId), LayerContents);
		}

		FUAFAnimNodeDescEx MakeLayerStackWithBase(const FUAFAnimNodeDescEx& BaseContent, const TArray<FUAFAnimNodeDescEx>& LayerContents)
		{
			UUAFLayerStack* LayerStack = NewObject<UUAFLayerStack>(GetTransientPackage(), NAME_None, RF_Transient);
			LayerStacks.Emplace(LayerStack);

			LayerStack->AnimNodeLayerConfig.BaseNodeDesc = BaseContent;
			LayerStack->AnimNodeLayerConfig.BaseLayerName = "Base";
			for (int32 ContentIndex = 0; ContentIndex < LayerContents.Num(); ++ContentIndex)
			{
				FUAFDefaultLayerNodeDesc LayerDesc;
				LayerDesc.LayerName = FName(*FString::Printf(TEXT("Layer%d"), ContentIndex + 1));
				LayerDesc.BlendMode = EUAFLayerBlendMode::Blend;
				LayerDesc.LayerProperties.BlendInTime.SetConstantValue(0.0f);
				LayerDesc.LayerProperties.BlendOutTime.SetConstantValue(0.0f);
				LayerDesc.Content = LayerContents[ContentIndex];
				LayerStack->AnimNodeLayerConfig.LayerNodeDescs.Add(TInstancedStruct<FUAFDefaultLayerNodeDesc>::Make(LayerDesc));
			}

			FUAFLayerStackNodeDesc StackDesc;
			StackDesc.LayerStack = LayerStack;
			return FUAFAnimNodeDescEx::Make(TInstancedStruct<FUAFAnimNodeDesc>::Make<FUAFLayerStackNodeDesc>(StackDesc), {});
		}

		void Build(const FUAFAnimNodeDescEx& InRootDesc)
		{
			RootDesc = InRootDesc;

			FUAFAnimGraphUpdateContext Context(nullptr, nullptr, GCReferences, DefaultDeltaTime);
			Root = RootDesc.Get()->CreateInstance(Context);
		}

		TArray<FUAFAnimOp*> Update(float DeltaTime = DefaultDeltaTime)
		{
			FUAFAnimGraphUpdateContext Context(nullptr, nullptr, GCReferences, DeltaTime);
			return UpdateGraph(Context, *Root);
		}

		// Updates, then evaluates the queued AnimOps into GRecordedPoses. Returns the number of poses the graph output.
		int32 TickAndEvaluate(float DeltaTime = DefaultDeltaTime)
		{
			GRecordedPoses.Reset();
			const TArray<FUAFAnimOp*> AnimOps = Update(DeltaTime);

			// Pose bundles allocate from the thread's MemStack, the evaluator has to go before the mark
			FMemMark MemMark(FMemStack::Get());
			TOptional<FUAFAnimOpValueEvaluationContext> RootContext = FUAFAnimOpValueEvaluationContext::Create(SetBinding.Get(), LabelBinding.Get(), nullptr, NAME_None);
			REQUIRE(RootContext.IsSet());

			TUniquePtr<FUAFAnimOpValueEvaluator> Evaluator = MakeUnique<FUAFAnimOpValueEvaluator>(nullptr, MoveTemp(*RootContext), 0);
			for (FUAFAnimOp* AnimOp : AnimOps)
			{
				AnimOp->EvaluateValues(*Evaluator);
			}

			const int32 NumOutputPoses = Evaluator->GetEvaluationStack().Num();
			Evaluator.Reset();
			return NumOutputPoses;
		}

		FUAFDefaultLayerNodeDesc& GetLayerDesc(int32 LayerStackIndex, int32 LayerDescIndex)
		{
			return LayerStacks[LayerStackIndex]->AnimNodeLayerConfig.LayerNodeDescs[LayerDescIndex].GetMutable();
		}
	};
}

UE::UAF::FUAFAnimNodePtr UE::UAF::Tests::LayerInputCache::FUAFTestMarkerPoseNodeDesc::CreateInstance(FUAFAnimGraphUpdateContext& Context) const
{
	return MakeAnimNode<FTestMarkerPoseNode>(Context, *this);
}

UE::UAF::FUAFAnimNodePtr UE::UAF::Tests::LayerInputCache::FUAFTestRecordPoseNodeDesc::CreateInstance(FUAFAnimGraphUpdateContext& Context) const
{
	return MakeAnimNode<FTestRecordPoseNode>(Context, *this);
}

UE::UAF::FUAFAnimNodePtr UE::UAF::Tests::LayerInputCache::FUAFTestTwoChildNodeDesc::CreateInstance(FUAFAnimGraphUpdateContext& Context) const
{
	return MakeAnimNode<FTestTwoChildNode>(Context, *this);
}

using namespace UE::UAF;
using namespace UE::UAF::Tests::LayerInputCache;

TEST_CASE("FUAFReadCachedLayerInputNode.ReadsPreviousLayerOutputWhenContentEvaluatesItsInputLast", "[UAF][UAFLayering][unit][MustPass]")
{
	// The content pushes its own pose before the reader runs. Copying the top of the stack would read that pose,
	// the cache keeps the reader on the base layer output.
	FLayerStackHarness Harness;
	Harness.Build(Harness.MakeLayerStack(/*BaseMarkerId*/ 1,
		{ MakeLayerContent(MakeMarker(2), MakeRecordedRead(/*LayerIndex*/ 1, /*RecordId*/ 1), /*LayerIndex*/ 1) }));

	CHECK(Harness.TickAndEvaluate() == 1);

	REQUIRE(GRecordedPoses.Reads.FindRef(1).Num() == 1);
	REQUIRE(GRecordedPoses.Markers.FindRef(1).Num() == 1);
	REQUIRE(GRecordedPoses.Markers.FindRef(2).Num() == 1);
	CHECK(GRecordedPoses.Reads[1][0].Pose == GRecordedPoses.Markers[1][0]);
	CHECK(GRecordedPoses.Reads[1][0].Pose != GRecordedPoses.Markers[2][0]);
}

TEST_CASE("FUAFReadCachedLayerInputNode.ReadersInOneLayerShareTheCachedPose", "[UAF][UAFLayering][unit][MustPass]")
{
	// Any number of readers in the content push the same pose, whatever order they evaluate in
	FLayerStackHarness Harness;
	Harness.Build(Harness.MakeLayerStack(/*BaseMarkerId*/ 1,
		{ MakeLayerContent(MakeRecordedRead(1, /*RecordId*/ 1), MakeRecordedRead(1, /*RecordId*/ 2), /*LayerIndex*/ 1) }));

	CHECK(Harness.TickAndEvaluate() == 1);

	REQUIRE(GRecordedPoses.Reads.FindRef(1).Num() == 1);
	REQUIRE(GRecordedPoses.Reads.FindRef(2).Num() == 1);
	REQUIRE(GRecordedPoses.Markers.FindRef(1).Num() == 1);
	CHECK(GRecordedPoses.Reads[1][0].Pose == GRecordedPoses.Markers[1][0]);
	CHECK(GRecordedPoses.Reads[2][0].Pose == GRecordedPoses.Markers[1][0]);
}

TEST_CASE("FUAFReadCachedLayerInputNode.EachLayerStackInstanceKeepsItsOwnCache", "[UAF][UAFLayering][unit][MustPass]")
{
	// Two instances of the same layer stack asset in one evaluation: each reader gets the base output of its own instance
	// A shared key would drop the second write, so the second reader would get the first instance's base output
	FLayerStackHarness Harness;
	const FUAFAnimNodeDescEx LayerStack = Harness.MakeLayerStack(/*BaseMarkerId*/ 1,
		{ MakeLayerContent(MakeMarker(2), MakeRecordedRead(1, /*RecordId*/ 1), /*LayerIndex*/ 1) });
	Harness.Build(MakeTwoChild(LayerStack, LayerStack));

	CHECK(Harness.TickAndEvaluate() == 1);

	REQUIRE(GRecordedPoses.Markers.FindRef(1).Num() == 2);
	REQUIRE(GRecordedPoses.Reads.FindRef(1).Num() == 2);
	CHECK(GRecordedPoses.Markers[1][0] != GRecordedPoses.Markers[1][1]);
	CHECK(GRecordedPoses.Reads[1][0].Pose == GRecordedPoses.Markers[1][0]);
	CHECK(GRecordedPoses.Reads[1][1].Pose == GRecordedPoses.Markers[1][1]);
}

TEST_CASE("FUAFReadCachedLayerInputNode.NestedLayerStackReadsItsOwnPreviousLayerOutput", "[UAF][UAFLayering][unit][MustPass]")
{
	// A layer stack inside a layer's content: its reader gets the inner base output, the outer reader the outer base output
	FLayerStackHarness Harness;
	const FUAFAnimNodeDescEx InnerLayerStack = Harness.MakeLayerStack(/*BaseMarkerId*/ 3,
		{ MakeLayerContent(MakeMarker(4), MakeRecordedRead(1, /*RecordId*/ 2), /*LayerIndex*/ 1) });
	Harness.Build(Harness.MakeLayerStack(/*BaseMarkerId*/ 1,
		{ MakeLayerContent(InnerLayerStack, MakeRecordedRead(1, /*RecordId*/ 1), /*LayerIndex*/ 1) }));

	CHECK(Harness.TickAndEvaluate() == 1);

	REQUIRE(GRecordedPoses.Reads.FindRef(1).Num() == 1);
	REQUIRE(GRecordedPoses.Reads.FindRef(2).Num() == 1);
	REQUIRE(GRecordedPoses.Markers.FindRef(1).Num() == 1);
	REQUIRE(GRecordedPoses.Markers.FindRef(3).Num() == 1);
	CHECK(GRecordedPoses.Reads[1][0].Pose == GRecordedPoses.Markers[1][0]);
	CHECK(GRecordedPoses.Reads[2][0].Pose == GRecordedPoses.Markers[3][0]);
}

TEST_CASE("FUAFReadCachedLayerInputNode.ReCreatedLayerReadsPreviousLayerOutput", "[UAF][UAFLayering][unit][MustPass]")
{
	// A layer the stack prunes and re-creates caches and reads the base output again
	FLayerStackHarness Harness;
	Harness.Build(Harness.MakeLayerStack(/*BaseMarkerId*/ 1,
		{ MakeLayerContent(MakeMarker(2), MakeRecordedRead(1, /*RecordId*/ 1), /*LayerIndex*/ 1) }));
	CHECK(Harness.TickAndEvaluate() == 1);

	Harness.GetLayerDesc(0, 0).LayerProperties.LayerEnabled.SetConstantValue(false);
	for (int32 TickIndex = 0; TickIndex < 3; ++TickIndex)
	{
		CHECK(Harness.TickAndEvaluate() == 1);
	}
	CHECK(GRecordedPoses.Reads.IsEmpty());

	Harness.GetLayerDesc(0, 0).LayerProperties.LayerEnabled.SetConstantValue(true);
	CHECK(Harness.TickAndEvaluate() == 1);

	REQUIRE(GRecordedPoses.Reads.FindRef(1).Num() == 1);
	REQUIRE(GRecordedPoses.Markers.FindRef(1).Num() == 1);
	CHECK(GRecordedPoses.Reads[1][0].Pose == GRecordedPoses.Markers[1][0]);
}

TEST_CASE("FUAFReadCachedLayerInputNode.BaseLayerReadsPoseHandedToLayerStackWhenContentEvaluatesItsInputLast", "[UAF][UAFLayering][unit][MustPass]")
{
	// Marker 9 stands in for the pose the outer tree hands to the layer stack. The base content pushes its own pose before
	// the reader runs, the cache keeps the reader on the pose handed in, and that pose stays on the stack for the outer tree.
	FLayerStackHarness Harness;
	const FUAFAnimNodeDescEx LayerStack = Harness.MakeLayerStackWithBase(
		MakeLayerContent(MakeMarker(2), MakeRecordedRead(/*LayerIndex*/ 0, /*RecordId*/ 1), /*LayerIndex*/ 0), {});
	Harness.Build(MakeTwoChild(MakeMarker(9), LayerStack));

	CHECK(Harness.TickAndEvaluate() == 1);

	REQUIRE(GRecordedPoses.Reads.FindRef(1).Num() == 1);
	REQUIRE(GRecordedPoses.Markers.FindRef(9).Num() == 1);
	REQUIRE(GRecordedPoses.Markers.FindRef(2).Num() == 1);
	CHECK(GRecordedPoses.Reads[1][0].Pose == GRecordedPoses.Markers[9][0]);
	CHECK(GRecordedPoses.Reads[1][0].Pose != GRecordedPoses.Markers[2][0]);
}

TEST_CASE("FUAFReadCachedLayerInputNode.ReadOutsideLayerStackPushesReferencePose", "[UAF][UAFLayering][unit][MustPass]")
{
	// Without a layer stack there is nothing to read, the reader falls back to the reference pose
	FScopedExpectedAnimationLog ExpectedLog(TEXT("is read outside a layer stack"));

	FLayerStackHarness Harness;
	Harness.Build(MakeRecordedRead(1, /*RecordId*/ 1));

	CHECK(Harness.TickAndEvaluate() == 1);

	REQUIRE(GRecordedPoses.Reads.FindRef(1).Num() == 1);
	CHECK(GRecordedPoses.Reads[1][0].bIsReferencePose);
}

TEST_CASE("FUAFLayerStackScope.MakeLayerInputCachedPoseKey.InvalidLayerIndexReadsReferencePose", "[UAF][UAFLayering][unit][MustPass]")
{
	// The stack has a base and one layer, so 5 is out of range. The key builder ensures, but an ensure only fires once per
	// call site and process, so the test absorbs it and checks the fallback instead: the reader gets the reference pose
	// and the evaluation stack stays balanced.
	FLayerStackHarness Harness;
	Harness.Build(Harness.MakeLayerStack(/*BaseMarkerId*/ 1,
		{ MakeLayerContent(MakeMarker(2), MakeRecordedRead(/*LayerIndex*/ 5, /*RecordId*/ 1), /*LayerIndex*/ 5) }));

	int32 NumOutputPoses = 0;
	{
		FEnsureScope EnsureScope;
		// The invalid key also logs an error when the input is cached
		FScopedExpectedAnimationLog ExpectedLog(TEXT("Tried to cache a pose with an invalid key"));
		NumOutputPoses = Harness.TickAndEvaluate();
	}

	CHECK(NumOutputPoses == 1);
	REQUIRE(GRecordedPoses.Reads.FindRef(1).Num() == 1);
	CHECK(GRecordedPoses.Reads[1][0].bIsReferencePose);
}
