// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "CoreMinimal.h"
#include "TestHarness.h"

#include "Curves/CurveFloat.h"
#include "Curves/CurveVector.h"
#include "BindableValue/UAFPropertyBinding.h"
#include "RigVMCore/RigVMGraphFunctionDefinition.h"
#include "StructUtils/InstancedStruct.h"
#include "UAF/BlendProfile/UAFBlendProfile.h"
#include "UAFAnimNodeTests.h"
#include "UAFAssetInstance.h"
#include "UAFCallFunctionNodeTestTypes.h"
#include "UAFOverrideAssetSlotNodeTests.h"
#include "UAFPerValueBlendTestFixture.h"
#include "UAF/AnimNodeCore/IUAFTransitionNode.h"
#include "UAF/AnimNodeCore/UAFAnimNode.h"
#include "UAF/AnimNodeCore/UAFAnimNodeFactory.h"
#include "UAF/AnimNodeCore/UAFAnimNodeReferenceCollector.h"
#include "UAF/AnimNodeCore/UAFAnimNodeUpdate.h"
#include "UAF/AnimNodes/IUAFAnimNodeTimeline.h"
#include "UAF/AnimNodes/UAFBlendByBoolNode.h"
#include "UAF/AnimNodes/UAFBlendProfileTransitionNode.h"
#include "UAF/AnimNodes/UAFDeadBlendTransitionNode.h"
#include "UAF/AnimNodes/UAFFreezeBlendTransitionNode.h"
#include "UAF/AnimNodes/UAFInertialBlendTransitionNode.h"
#include "UAF/AnimNodes/UAFInstantTransitionDesc.h"
#include "UAF/AnimNodes/UAFNullPoseNode.h"
#include "UAF/AnimNodes/UAFOverrideAssetSlotNode.h"
#include "UAF/AnimNodes/UAFSimpleTransitionNode.h"
#include "UObject/StrongObjectPtr.h"

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <limits>

namespace UE::UAF::OverrideAssetSlotTests
{
	// The behavior that the test factory gives to an asset. The factory reads these values for each asset.
	// Thus one test can use two overrides that have different timelines.
	struct FTestAssetParams
	{
		float Duration = 1.0f;
		float InitialTime = 0.0f;
		bool bLoops = false;
		// Set this flag to give a Duration of zero. It represents a node that does not know its own length.
		bool bReportZeroDuration = false;
		// The time at which bHasFinished becomes true. A negative value selects the time of Duration.
		float FinishAfterTime = -1.0f;
		// Clear this flag to make the factory give a leaf node that has no timeline interface.
		bool bHasTimeline = true;
	};

	// The factory reads this data, and each test examines it
	struct FTestEnv
	{
		TMap<UObject*, FTestAssetParams> AssetParams;
		int32 LeafConstructionCount = 0;
		int32 TimelineConstructionCount = 0;
		int32 TimelineInitCount = 0;
		float LastTimelineTime = 0.0f;
		// The destruction of the slot and override nodes, in the order that it occurs
		TArray<FString> DestructionLog;
	};

	// A small leaf node that gives a pose. It represents a fallback branch, or an override with no timeline.
	class FTestLeafNode : public FUAFAnimNode
	{
	public:
		FTestLeafNode(FUAFAnimGraphUpdateContext& Context, FTestEnv* InEnv)
			: FUAFAnimNode(Context)
		{
			InitializeAs<FTestLeafNode>(Context);

			// A leaf node must give an output
			SetPostAnimOp(&PostOp);

			if (InEnv != nullptr)
			{
				++InEnv->LeafConstructionCount;
			}
		}

	private:
		Tests::FUAFDummyPostAnimOp PostOp;
	};

	// A node that represents an asset player. It increases its own clock, and it gives a timeline. The node
	// under test uses that timeline to calculate when to start its automatic blend out.
	class FTestTimelineNode : public FUAFAnimNode, public IUAFAnimNodeTimeline
	{
	public:
		FTestTimelineNode(FUAFAnimGraphUpdateContext& Context, const FTestAssetParams& InParams, FTestEnv* InEnv)
			: FUAFAnimNode(Context)
			, Params(InParams)
			, Env(InEnv)
			, CurrentTime(InParams.InitialTime)
		{
			InitializeAs<FTestTimelineNode>(Context);

			SetPostAnimOp(&PostOp);

			if (InEnv != nullptr)
			{
				++InEnv->TimelineConstructionCount;
			}
		}

		virtual ~FTestTimelineNode() override
		{
			if (Env != nullptr)
			{
				Env->DestructionLog.Add(TEXT("~Override"));
			}
		}

		// IUAFAnimNodeTimeline impl
		virtual void GetTimelineState(FUAFAnimNodeTimelineState& OutTimelineState) const override
		{
			OutTimelineState.CurrentTime = CurrentTime;
			OutTimelineState.Duration = Params.bReportZeroDuration ? 0.0f : Params.Duration;
			OutTimelineState.bIsLooping = Params.bLoops;

			const float FinishTime = Params.FinishAfterTime >= 0.0f ? Params.FinishAfterTime : Params.Duration;
			OutTimelineState.bHasFinished = !Params.bLoops && CurrentTime >= FinishTime;
		}

		virtual void SetTimelineInitParams(const FUAFAnimNodeTimelineInitParams& InitParams) override
		{
			REQUIRE(InitParams.Type == EUAFAnimNodeTimelineInitType::Time);
			CurrentTime = InitParams.Offset;
			if (Env != nullptr)
			{
				++Env->TimelineInitCount;
			}
		}

		virtual void* GetInterface(FUAFAnimNodeInterfaceId Id, FUAFAnimNodeVisitorStack& VisitorStack) override
		{
			if (Id == IUAFAnimNodeTimeline::InterfaceId)
			{
				return static_cast<IUAFAnimNodeTimeline*>(this);
			}
			return FUAFAnimNode::GetInterface(Id, VisitorStack);
		}

		float GetCurrentTime() const { return CurrentTime; }

	protected:
		virtual void PreUpdate(FUAFAnimGraphUpdateContext& Context) override
		{
			CurrentTime += Context.GetDeltaTime();
			if (Env != nullptr)
			{
				Env->LastTimelineTime = CurrentTime;
			}
		}

	private:
		Tests::FUAFDummyPostAnimOp PostOp;
		FTestAssetParams Params;
		FTestEnv* Env = nullptr;
		float CurrentTime = 0.0f;
	};

	// The node under test. It records its destruction, so a test can find whether it outlives its override.
	class FTestSlotNode : public FUAFOverrideAssetSlotNode
	{
	public:
		FTestSlotNode(FUAFAnimGraphUpdateContext& Context, const FUAFOverrideAssetSlotNodeDesc& InDesc, FTestEnv* InEnv)
			: FUAFOverrideAssetSlotNode(Context, InDesc)
			, Env(InEnv)
		{
		}

		virtual ~FTestSlotNode() override
		{
			if (Env != nullptr)
			{
				Env->DestructionLog.Add(TEXT("~Slot"));
			}
		}

	private:
		FTestEnv* Env = nullptr;
	};

	// This object registers a test asset class with the anim node factory for one test.
	// You must remove the registration at the end of the test. RegisterAsset fails an assertion if you
	// register the same class two times.
	struct FScopedTestAssetRegistration
	{
		explicit FScopedTestAssetRegistration(FTestEnv& InEnv)
		{
			FTestEnv* EnvPtr = &InEnv;
			RegisteredPath = FUAFAnimNodeFactory::RegisterAsset(UCurveFloat::StaticClass(),
				[EnvPtr](UObject* Object, FUAFAnimGraphUpdateContext& Context) -> FUAFAnimNodePtr
				{
					const FTestAssetParams* Params = EnvPtr->AssetParams.Find(Object);
					const FTestAssetParams ResolvedParams = Params != nullptr ? *Params : FTestAssetParams();

					if (!ResolvedParams.bHasTimeline)
					{
						return MakeAnimNode<FTestLeafNode>(Context, EnvPtr);
					}

					return MakeAnimNode<FTestTimelineNode>(Context, ResolvedParams, EnvPtr);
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

	// This collector keeps each object reference that it receives. A test then examines the references that
	// AddReferencedObjects gave to it.
	class FRecordingReferenceCollector : public FReferenceCollector
	{
	public:
		virtual bool IsIgnoringArchetypeRef() const override { return false; }
		virtual bool IsIgnoringTransient() const override { return false; }

		bool Contains(const UObject* Object) const { return Referenced.Contains(Object); }
		int32 Num() const { return Referenced.Num(); }

	protected:
		virtual void HandleObjectReference(UObject*& InObject, const UObject* InReferencingObject, const FProperty* InReferencingProperty) override
		{
			if (InObject != nullptr)
			{
				Referenced.Add(InObject);
			}
		}

	private:
		TSet<const UObject*> Referenced;
	};

	// This object updates an Override Asset Slot node many times.
	//
	// VariablesOwner is null. FBindableStruct therefore uses its constant value. Thus a test can send a new
	// request when it changes the description that it owns.
	struct FSlotHarness
	{
		FTestEnv Env;
		FUAFOverrideAssetSlotNodeDesc Desc;
		FUAFAnimNodeReferenceCollector GCReferences;
		FUAFAnimNodePtr Root;
		float ElapsedTime = 0.0f;

		~FSlotHarness()
		{
			// When you release the last reference to a node, the node goes into a list for destruction. That
			// operation fails an assertion if there is no update context. Therefore destroy the graph inside
			// a context. The other anim node tests use the same method.
			if (Root.IsValid())
			{
				FUAFAnimGraphUpdateContext Context(nullptr, nullptr, GCReferences, 0.0f);
				Root = nullptr;
			}
		}

		void SetRequest(const FUAFOverrideAssetRequest& Request)
		{
			Desc.Request.SetConstantValue(FInstancedStruct::Make<FUAFOverrideAssetRequest>(Request));
		}

		void UseTestFallback()
		{
			FUAFTestFallbackDesc FallbackDesc;
			FallbackDesc.Env = &Env;
			// Each call to Make below gives the type as a template argument. You must do this.
			// If you do not give the type, the compiler selects Make(TArgs&&...) for an argument that is not
			// constant. That function then uses the base structure as its type, and it removes the members
			// of the derived structure. The compiler gives no error or warning.
			Desc.Fallback.Build(TInstancedStruct<FUAFAnimNodeDesc>::Make<FUAFTestFallbackDesc>(FallbackDesc), {});
		}

		// Makes the node and does its first update. Both operations need a live context.
		void Build()
		{
			FUAFAnimGraphUpdateContext Context(nullptr, nullptr, GCReferences, DefaultDeltaTime);
			Root = Desc.CreateInstance(Context);
			REQUIRE(Root.IsValid());
			UpdateGraph(Context, *Root);
			ElapsedTime += DefaultDeltaTime;
		}

		TArray<FUAFAnimOp*> Tick(float DeltaTime)
		{
			FUAFAnimGraphUpdateContext Context(nullptr, nullptr, GCReferences, DeltaTime);
			TArray<FUAFAnimOp*> AnimOps = UpdateGraph(Context, *Root);
			ElapsedTime += DeltaTime;
			return AnimOps;
		}

		void TickFor(float TotalTime, float DeltaTime)
		{
			const int32 NumTicks = FMath::CeilToInt(TotalTime / DeltaTime);
			for (int32 TickIndex = 0; TickIndex < NumTicks; ++TickIndex)
			{
				Tick(DeltaTime);
			}
		}

		const FUAFAnimNodePtr& GetChild() const { return Root->GetChildAt(0); }

		bool IsChildTransition() const { return Cast<IUAFTransitionNode>(GetChild().GetReference()) != nullptr; }

		static constexpr float DefaultDeltaTime = 1.0f / 60.0f;
	};

	static TInstancedStruct<FUAFTransitionDesc> MakeSimpleTransition(float Duration)
	{
		FUAFSimpleTransitionDesc TransitionDesc;
		TransitionDesc.Duration = Duration;
		return TInstancedStruct<FUAFTransitionDesc>::Make<FUAFSimpleTransitionDesc>(TransitionDesc);
	}

	static UCurveFloat* MakeTestAsset(FTestEnv& Env, const FTestAssetParams& Params)
	{
		UCurveFloat* Asset = NewObject<UCurveFloat>(GetTransientPackage(), UCurveFloat::StaticClass(), NAME_None, RF_Transient);
		Env.AssetParams.Add(Asset, Params);
		return Asset;
	}

	// Updates the harness until the blend back to the fallback pose completes. The times are relative to
	// OverrideStartTime. A time stays negative if the blend out did not start or did not complete.
	static void MeasureBlendOut(FSlotHarness& Harness, float DeltaTime, float OverrideStartTime, float& OutStartTime, float& OutEndTime)
	{
		OutStartTime = -1.0f;
		OutEndTime = -1.0f;
		bool bWasBlendingOut = false;

		for (int32 TickIndex = 0; TickIndex < 200; ++TickIndex)
		{
			Harness.Tick(DeltaTime);

			const bool bIsBlendingOut = Harness.IsChildTransition();
			if (bIsBlendingOut && !bWasBlendingOut)
			{
				OutStartTime = Harness.ElapsedTime - OverrideStartTime;
			}
			else if (!bIsBlendingOut && bWasBlendingOut)
			{
				OutEndTime = Harness.ElapsedTime - OverrideStartTime;
				return;
			}
			bWasBlendingOut = bIsBlendingOut;
		}
	}
}

UE::UAF::FUAFAnimNodePtr FUAFTestFallbackDesc::CreateInstance(UE::UAF::FUAFAnimGraphUpdateContext& Context) const
{
	return UE::UAF::MakeAnimNode<UE::UAF::OverrideAssetSlotTests::FTestLeafNode>(Context, Env);
}

// ---------------------------------------------------------------------------
// FUAFTransitionDesc::GetDuration
// ---------------------------------------------------------------------------

TEST_CASE("FUAFTransitionDesc.GetDurationReportsBlendLength", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;

	// The base class gives zero. You must read zero as an unknown length and not as an immediate blend.
	FUAFTransitionDesc BaseDesc;
	FUAFAnimNodeReferenceCollector Collector;
	FUAFAnimGraphUpdateContext DummyContext(nullptr, nullptr, Collector, 0.033f);
	
	CHECK_EQUAL(BaseDesc.GetDuration(DummyContext), 0.0f);

	FUAFSimpleTransitionDesc SimpleDesc;
	SimpleDesc.Duration = 0.37f;
	CHECK_EQUAL(SimpleDesc.GetDuration(DummyContext), 0.37f);

	FUAFInertialBlendTransitionDesc InertialDesc;
	InertialDesc.Duration = 0.37f;
	CHECK_EQUAL(InertialDesc.GetDuration(DummyContext), 0.37f);

	FUAFDeadBlendTransitionDesc DeadBlendDesc;
	DeadBlendDesc.Duration = 0.37f;
	CHECK_EQUAL(DeadBlendDesc.GetDuration(DummyContext), 0.37f);

	FUAFFreezeBlendTransitionDesc FreezeBlendDesc;
	FreezeBlendDesc.Duration = 0.37f;
	CHECK_EQUAL(FreezeBlendDesc.GetDuration(DummyContext), 0.37f);

	// A blend profile transition uses the length of the simple transition. It declares no length itself.
	FUAFBlendProfileTransitionDesc BlendProfileDesc;
	BlendProfileDesc.Duration = 0.37f;
	CHECK_EQUAL(BlendProfileDesc.GetDuration(DummyContext), 0.37f);
}

// ---------------------------------------------------------------------------
// Blend profile transition
// ---------------------------------------------------------------------------

namespace UE::UAF::OverrideAssetSlotTests
{
	// A blend profile with a skeleton, as an authored profile asset has one
	static TStrongObjectPtr<UUAFBlendProfile> MakeSkeletalBlendProfile(const Tests::PerValueBlend::FPerValueEvaluatorFixture& Fixture)
	{
		const Tests::PerValueBlend::FBlendProfileTable Table(Fixture.Skeleton.Get());
		return Table.MakeBlendProfile(EUAFBlendProfileType::TimeFactor);
	}

	// A function reference that is not None, without needing a real RigVM asset
	static FAnimNextFunctionReference MakeBlendProfileFunctionReference()
	{
		FRigVMGraphFunctionHeader Header;
		Header.Name = TEXT("GetBlendProfile");
		Header.LibraryPointer = FRigVMGraphFunctionIdentifier(FSoftObjectPath(), FString(), FGuid::NewGuid());
		return FAnimNextFunctionReference::FromHeader(Header, nullptr);
	}

	// Binds InDesc's blend profile to a function that the test script component on InInstance answers with InTrace.ReturnedObject
	static void BindBlendProfileToFunction(FUAFBlendProfileTransitionDesc& InDesc, FUAFAssetInstance& InInstance, CallFunctionNodeTests::FCallTrace& InTrace)
	{
		InInstance.GetOrAddComponent<FUAFCallFunctionTestScriptComponent>().Trace = &InTrace;

		FUAFPropertyBinding Binding;
		Binding.SourceType = EUAFBindingSourceType::Function;
		Binding.FunctionCall = FUAFFunctionCall(MakeBlendProfileFunctionReference(), {});
		InDesc.BlendProfile.SetBinding(MoveTemp(Binding));
	}

	static bool IsSimpleTransition(const FUAFAnimNodePtr& InTransition)
	{
		return InTransition->GetTypeId() == FUAFSimpleTransitionNode::AnimNodeTypeId;
	}
}

TEST_CASE("FUAFBlendProfileTransitionDesc.BlendProfileFiltersToBlendProfileClass", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;

	// The editor variable picker lists only variables of the object class.
	// Without the class, the picker offers no blend profile variables.
	FUAFBlendProfileTransitionDesc Desc;
	CHECK(Desc.BlendProfile.GetObjectClass() == UUAFBlendProfile::StaticClass());
	CHECK_FALSE(Desc.BlendProfile.HasBinding());
	CHECK(Desc.BlendProfile.GetValue<UUAFBlendProfile>(nullptr) == nullptr);

	TStrongObjectPtr<UUAFBlendProfile> BlendProfile(NewObject<UUAFBlendProfile>(GetTransientPackage(), NAME_None, RF_Transient));
	Desc.BlendProfile.SetConstantValue(BlendProfile.Get());

	// A blend profile picked directly on the node, with no variable bound, must still resolve.
	CHECK(Desc.BlendProfile.GetValue<UUAFBlendProfile>(nullptr) == BlendProfile.Get());
}

TEST_CASE("FUAFBlendProfileTransitionDesc.BoundBlendProfileGivesBlendProfileTransition", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;
	using namespace UE::UAF::OverrideAssetSlotTests;

	Tests::PerValueBlend::FPerValueEvaluatorFixture Fixture;
	const TStrongObjectPtr<UUAFBlendProfile> BlendProfile = MakeSkeletalBlendProfile(Fixture);

	CallFunctionNodeTests::FCallTrace Trace;
	Trace.ReturnedObject = BlendProfile.Get();
	FUAFAssetInstance Instance;
	FUAFBlendProfileTransitionDesc Desc;
	Desc.Duration = 0.2f;
	BindBlendProfileToFunction(Desc, Instance, Trace);

	FUAFAnimNodeReferenceCollector GCReferences;
	FUAFAnimGraphUpdateContext Context(nullptr, &Instance, GCReferences, 0.0f);
	const FUAFAnimNodePtr Transition = Desc.CreateInstance(Context, MakeAnimNode<FUAFNullPoseNode>(Context), MakeAnimNode<FUAFNullPoseNode>(Context));
	REQUIRE(Transition);
	CHECK(Trace.DispatchedFunctions.Num() == 1);
	CHECK_FALSE(IsSimpleTransition(Transition));
}

TEST_CASE("FUAFBlendProfileTransitionNode.ReportsBoundBlendProfileAfterTheBindingChanges", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;
	using namespace UE::UAF::OverrideAssetSlotTests;

	Tests::PerValueBlend::FPerValueEvaluatorFixture Fixture;
	const TStrongObjectPtr<UUAFBlendProfile> BlendProfile = MakeSkeletalBlendProfile(Fixture);

	CallFunctionNodeTests::FCallTrace Trace;
	Trace.ReturnedObject = BlendProfile.Get();
	FUAFAssetInstance Instance;
	FUAFBlendProfileTransitionDesc Desc;
	Desc.Duration = 0.2f;
	BindBlendProfileToFunction(Desc, Instance, Trace);

	FUAFAnimNodeReferenceCollector GCReferences;
	FUAFAnimGraphUpdateContext Context(nullptr, &Instance, GCReferences, 0.0f);
	const FUAFAnimNodePtr Transition = Desc.CreateInstance(Context, MakeAnimNode<FUAFNullPoseNode>(Context), MakeAnimNode<FUAFNullPoseNode>(Context));
	REQUIRE(Transition);
	REQUIRE_FALSE(IsSimpleTransition(Transition));

	// Gameplay can change the bound value during the blend, and then only the transition node keeps the profile.
	Trace.ReturnedObject = nullptr;

	FRecordingReferenceCollector Collector;
	GCReferences.AddReferencedObjects(Collector);
	CHECK(Collector.Contains(BlendProfile.Get()));
}

TEST_CASE("FUAFBlendProfileTransitionDesc.MissingBlendProfileGivesSimpleTransition", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;
	using namespace UE::UAF::OverrideAssetSlotTests;

	FUAFBlendProfileTransitionDesc Desc;
	Desc.Duration = 0.2f;

	FUAFAnimNodeReferenceCollector GCReferences;
	FUAFAnimGraphUpdateContext Context(nullptr, nullptr, GCReferences, 0.0f);
	const FUAFAnimNodePtr Transition = Desc.CreateInstance(Context, MakeAnimNode<FUAFNullPoseNode>(Context), MakeAnimNode<FUAFNullPoseNode>(Context));
	REQUIRE(Transition);
	CHECK(IsSimpleTransition(Transition));
}

TEST_CASE("FUAFBlendProfileTransitionDesc.BlendProfileWithoutSkeletonGivesSimpleTransition", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;
	using namespace UE::UAF::OverrideAssetSlotTests;

	// A profile made at runtime has no skeleton, and the blend can't map its bone weights.
	TStrongObjectPtr<UUAFBlendProfile> BlendProfile(NewObject<UUAFBlendProfile>(GetTransientPackage(), NAME_None, RF_Transient));

	FUAFBlendProfileTransitionDesc Desc;
	Desc.Duration = 0.2f;
	Desc.BlendProfile.SetConstantValue(BlendProfile.Get());

	FUAFAnimNodeReferenceCollector GCReferences;
	FUAFAnimGraphUpdateContext Context(nullptr, nullptr, GCReferences, 0.0f);
	const FUAFAnimNodePtr Transition = Desc.CreateInstance(Context, MakeAnimNode<FUAFNullPoseNode>(Context), MakeAnimNode<FUAFNullPoseNode>(Context));
	REQUIRE(Transition);
	CHECK(IsSimpleTransition(Transition));
}

TEST_CASE("FUAFBlendProfileTransitionNode.ReportsBlendProfileToGC", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;
	using namespace UE::UAF::OverrideAssetSlotTests;

	Tests::PerValueBlend::FPerValueEvaluatorFixture Fixture;
	const TStrongObjectPtr<UUAFBlendProfile> BlendProfile = MakeSkeletalBlendProfile(Fixture);

	FUAFBlendProfileTransitionDesc Desc;
	Desc.Duration = 0.2f;
	Desc.BlendProfile.SetConstantValue(BlendProfile.Get());

	FUAFAnimNodeReferenceCollector GCReferences;
	FUAFAnimGraphUpdateContext Context(nullptr, nullptr, GCReferences, 0.0f);
	const FUAFAnimNodePtr Transition = Desc.CreateInstance(Context, MakeAnimNode<FUAFNullPoseNode>(Context), MakeAnimNode<FUAFNullPoseNode>(Context));
	REQUIRE(Transition);
	REQUIRE_FALSE(IsSimpleTransition(Transition));

	// A constant profile takes the same reporting path as a bound one.
	FRecordingReferenceCollector Collector;
	GCReferences.AddReferencedObjects(Collector);
	CHECK(Collector.Contains(BlendProfile.Get()));
}

TEST_CASE("FUAFBlendProfileTransitionDesc.IgnoresObjectThatIsNotABlendProfile", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;
	using namespace UE::UAF::OverrideAssetSlotTests;

	// Sub-property and function bindings don't check the class of the object they resolve, so the value can be any object.
	// Such a value must give a plain blend, not a blend profile transition that uses the object.
	TStrongObjectPtr<UCurveFloat> NotABlendProfile(NewObject<UCurveFloat>(GetTransientPackage(), NAME_None, RF_Transient));

	FUAFBlendProfileTransitionDesc Desc;
	Desc.Duration = 0.2f;
	Desc.BlendProfile.SetConstantValue(NotABlendProfile.Get());

	FUAFAnimNodeReferenceCollector GCReferences;
	FUAFAnimGraphUpdateContext Context(nullptr, nullptr, GCReferences, 0.0f);
	const FUAFAnimNodePtr Transition = Desc.CreateInstance(Context, MakeAnimNode<FUAFNullPoseNode>(Context), MakeAnimNode<FUAFNullPoseNode>(Context));
	REQUIRE(Transition);
	CHECK(IsSimpleTransition(Transition));

	FRecordingReferenceCollector Collector;
	GCReferences.AddReferencedObjects(Collector);
	CHECK_FALSE(Collector.Contains(NotABlendProfile.Get()));
}

// ---------------------------------------------------------------------------
// Desc wiring
// ---------------------------------------------------------------------------

TEST_CASE("FUAFOverrideAssetSlotNodeDesc.RequestStructClassIsSetByDefault", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;

	// This class restricts the variable picker in the editor to variables that hold a request
	FUAFOverrideAssetSlotNodeDesc Desc;
	CHECK_EQUAL(Desc.Request.GetStructClass(), FUAFOverrideAssetRequest::StaticStruct());
}

// ---------------------------------------------------------------------------
// CreateInstance contract
// ---------------------------------------------------------------------------

TEST_CASE("FUAFAnimNodeDesc.CreateInstanceAlwaysGivesAValidNode", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;
	using namespace UE::UAF::OverrideAssetSlotTests;

	FUAFAnimNodeReferenceCollector GCReferences;
	FUAFAnimNodePtr BlendByBoolNode;
	FUAFAnimNodePtr FallbackNode;

	{
		FUAFAnimGraphUpdateContext Context(nullptr, nullptr, GCReferences, 0.0f);

		// A Blend By Bool description with no branch on either pin. It cannot select a child, but it must
		// still give a valid node. Callers put the result directly into a child slot, and a null child makes
		// the complete graph give the bind pose.
		FUAFBlendByBoolNodeDesc BlendByBoolDesc;
		BlendByBoolNode = BlendByBoolDesc.CreateInstance(Context);
		CHECK(BlendByBoolNode.IsValid());

		// The fallback branch of the Override Asset Slot node uses the same rule
		FUAFOverrideAssetSlotNodeDesc SlotDesc;
		FUAFTestFallbackDesc EmptyFallbackDesc;
		SlotDesc.Fallback.Build(TInstancedStruct<FUAFAnimNodeDesc>::Make<FUAFTestFallbackDesc>(EmptyFallbackDesc), {});
		FallbackNode = SlotDesc.Fallback.Get()->CreateInstance(Context);
		CHECK(FallbackNode.IsValid());
	}

	// Release the nodes inside a context, as the other anim node tests do
	{
		FUAFAnimGraphUpdateContext Context(nullptr, nullptr, GCReferences, 0.0f);
		BlendByBoolNode = nullptr;
		FallbackNode = nullptr;
	}
}

// ---------------------------------------------------------------------------
// Request serial numbers
// ---------------------------------------------------------------------------

TEST_CASE("FUAFOverrideAssetRequest.NewRequestPlaysNothing", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;

	// A new request must look the same as the default request that the node holds. Thus the node finds no
	// change, and it continues to play its fallback pose.
	const FUAFOverrideAssetRequest Request;
	CHECK_EQUAL(Request.Asset, static_cast<UObject*>(nullptr));
	CHECK_EQUAL(Request.RequestId, 0);
	CHECK_EQUAL(Request.StartTime, 0.0f);
	CHECK_EQUAL(Request.PlayRate, 1.0f);
	CHECK(Request.bAutoBlendOut);
	CHECK_FALSE(Request.BlendInOverride.IsValid());
	CHECK_FALSE(Request.BlendOutOverride.IsValid());
}

TEST_CASE("FUAFOverrideAssetSlotNode.InitialTimingUsesAssetSeconds", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;
	using namespace UE::UAF::OverrideAssetSlotTests;

	const float StartTime = GENERATE(0.0f, 0.75f);
	const float PlayRate = GENERATE(0.0f, 0.5f, 1.0f, 2.0f, -1.0f);
	constexpr float DeltaTime = FSlotHarness::DefaultDeltaTime;
	FSlotHarness Harness;
	Harness.UseTestFallback();
	FScopedTestAssetRegistration Registration(Harness.Env);
	Harness.Build();

	FTestAssetParams Params;
	Params.Duration = 4.0f;
	Params.InitialTime = 0.25f;
	FUAFOverrideAssetRequest Request;
	Request.Asset = MakeTestAsset(Harness.Env, Params);
	Request.StartTime = StartTime;
	Request.PlayRate = PlayRate;
	Request.BlendInOverride = MakeSimpleTransition(0.0f);
	Request.bAutoBlendOut = false;
	Harness.SetRequest(Request);

	const float InitialTime = StartTime == 0.0f ? Params.InitialTime : StartTime;
	for (int32 TickIndex = 1; TickIndex <= 3; ++TickIndex)
	{
		Harness.Tick(DeltaTime);
		CHECK(FMath::IsNearlyEqual(Harness.Env.LastTimelineTime, InitialTime + TickIndex * DeltaTime * PlayRate, UE_KINDA_SMALL_NUMBER));
	}

	CHECK_EQUAL(Harness.Env.TimelineConstructionCount, 1);
	const int32 ExpectedInitCount = StartTime == 0.0f ? 0 : 1;
	CHECK_EQUAL(Harness.Env.TimelineInitCount, ExpectedInitCount);
	// The default rate needs no wrapper. Nondefault rates use the existing modifier's single child.
	const int32 ExpectedNumChildren = PlayRate == 1.0f ? 0 : 1;
	CHECK_EQUAL(Harness.GetChild()->GetNumChildren(), ExpectedNumChildren);
}

TEST_CASE("FUAFOverrideAssetSlotNode.TimingChangesApplyOnlyToANewRequest", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;
	using namespace UE::UAF::OverrideAssetSlotTests;

	constexpr float DeltaTime = FSlotHarness::DefaultDeltaTime;
	FSlotHarness Harness;
	Harness.UseTestFallback();
	FScopedTestAssetRegistration Registration(Harness.Env);
	Harness.Build();

	FTestAssetParams Params;
	Params.Duration = 4.0f;
	FUAFOverrideAssetRequest Request;
	Request.Asset = MakeTestAsset(Harness.Env, Params);
	Request.StartTime = 0.25f;
	Request.PlayRate = 2.0f;
	Request.BlendInOverride = MakeSimpleTransition(0.0f);
	Request.bAutoBlendOut = false;
	Harness.SetRequest(Request);
	Harness.Tick(DeltaTime);

	Request.StartTime = 0.75f;
	Request.PlayRate = 0.5f;
	Harness.SetRequest(Request);
	Harness.Tick(DeltaTime);
	CHECK_EQUAL(Harness.Env.TimelineConstructionCount, 1);
	CHECK_EQUAL(Harness.Env.TimelineInitCount, 1);
	CHECK(FMath::IsNearlyEqual(Harness.Env.LastTimelineTime, 0.25f + 2.0f * DeltaTime * 2.0f, UE_KINDA_SMALL_NUMBER));

	++Request.RequestId;
	Harness.SetRequest(Request);
	Harness.Tick(DeltaTime);
	CHECK_EQUAL(Harness.Env.TimelineConstructionCount, 2);
	CHECK_EQUAL(Harness.Env.TimelineInitCount, 2);
	CHECK(FMath::IsNearlyEqual(Harness.Env.LastTimelineTime, 0.75f + DeltaTime * 0.5f, UE_KINDA_SMALL_NUMBER));
}

TEST_CASE("FUAFOverrideAssetSlotNode.NonFiniteTimingIsUnplayable", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;
	using namespace UE::UAF::OverrideAssetSlotTests;

	const float InvalidValue = GENERATE(std::numeric_limits<float>::infinity(), std::numeric_limits<float>::quiet_NaN());
	const bool bInvalidStartTime = GENERATE(false, true);
	FSlotHarness Harness;
	Harness.UseTestFallback();
	FScopedTestAssetRegistration Registration(Harness.Env);
	Harness.Build();

	FUAFOverrideAssetRequest Request;
	Request.Asset = MakeTestAsset(Harness.Env, FTestAssetParams());
	Request.BlendInOverride = MakeSimpleTransition(0.0f);
	Request.BlendOutOverride = MakeSimpleTransition(0.0f);
	Harness.SetRequest(Request);
	Harness.Tick(FSlotHarness::DefaultDeltaTime);
	const int32 FallbackCount = Harness.Env.LeafConstructionCount;

	++Request.RequestId;
	if (bInvalidStartTime)
	{
		Request.StartTime = InvalidValue;
	}
	else
	{
		Request.PlayRate = InvalidValue;
	}
	Harness.SetRequest(Request);
	Harness.Tick(FSlotHarness::DefaultDeltaTime);
	Harness.Tick(FSlotHarness::DefaultDeltaTime);
	CHECK_EQUAL(Harness.Env.TimelineConstructionCount, 1);
	CHECK_EQUAL(Harness.Env.LeafConstructionCount, FallbackCount + 1);
	CHECK_FALSE(Harness.IsChildTransition());
}

TEST_CASE("FUAFOverrideAssetSlotNode.ChangedAssetStartsAnOverrideWithoutASerialNumber", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;
	using namespace UE::UAF::OverrideAssetSlotTests;

	FSlotHarness Harness;
	Harness.UseTestFallback();
	FScopedTestAssetRegistration Registration(Harness.Env);
	Harness.Build();

	FTestAssetParams Params;
	Params.Duration = 100.0f;

	// Only the asset is set. A caller does not need the serial number for this request, and this is the
	// condition that gameplay, Blueprint and Verse all use most.
	FUAFOverrideAssetRequest Request;
	Request.Asset = MakeTestAsset(Harness.Env, Params);
	Request.BlendInOverride = MakeSimpleTransition(0.0f);
	CHECK_EQUAL(Request.RequestId, 0);
	Harness.SetRequest(Request);
	Harness.Tick(FSlotHarness::DefaultDeltaTime);

	CHECK_EQUAL(Harness.Env.TimelineConstructionCount, 1);

	// A second, different asset also starts a new override without any serial number
	Request.Asset = MakeTestAsset(Harness.Env, Params);
	Harness.SetRequest(Request);
	Harness.Tick(FSlotHarness::DefaultDeltaTime);

	CHECK_EQUAL(Harness.Env.TimelineConstructionCount, 2);
}

TEST_CASE("FUAFOverrideAssetSlotNode.SameAssetNeedsASerialNumberToReplay", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;
	using namespace UE::UAF::OverrideAssetSlotTests;

	FSlotHarness Harness;
	Harness.UseTestFallback();
	FScopedTestAssetRegistration Registration(Harness.Env);
	Harness.Build();

	FTestAssetParams Params;
	Params.Duration = 100.0f;
	UCurveFloat* Asset = MakeTestAsset(Harness.Env, Params);

	FUAFOverrideAssetRequest Request;
	Request.Asset = Asset;
	Request.BlendInOverride = MakeSimpleTransition(0.0f);
	Harness.SetRequest(Request);
	Harness.Tick(FSlotHarness::DefaultDeltaTime);
	REQUIRE(Harness.Env.TimelineConstructionCount == 1);

	// The same request again must not start the override a second time. The request stays in the variable
	// on each update, and thus the node must ignore it.
	Harness.SetRequest(Request);
	Harness.TickFor(0.2f, FSlotHarness::DefaultDeltaTime);
	CHECK_EQUAL(Harness.Env.TimelineConstructionCount, 1);

	// A larger serial number starts the same asset again
	Request.RequestId = 1;
	Harness.SetRequest(Request);
	Harness.Tick(FSlotHarness::DefaultDeltaTime);
	CHECK_EQUAL(Harness.Env.TimelineConstructionCount, 2);
}

TEST_CASE("FUAFOverrideAssetSlotNode.BlendChangesAloneDoNotRestartTheOverride", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;
	using namespace UE::UAF::OverrideAssetSlotTests;

	FSlotHarness Harness;
	Harness.UseTestFallback();
	FScopedTestAssetRegistration Registration(Harness.Env);
	Harness.Build();

	FTestAssetParams Params;
	Params.Duration = 100.0f;

	FUAFOverrideAssetRequest Request;
	Request.Asset = MakeTestAsset(Harness.Env, Params);
	Request.BlendInOverride = MakeSimpleTransition(0.0f);
	Harness.SetRequest(Request);
	Harness.Tick(FSlotHarness::DefaultDeltaTime);
	REQUIRE(Harness.Env.TimelineConstructionCount == 1);

	// The node compares the asset and the serial number, and not the complete structure. A change to the
	// blend fields alone describes how the override starts and ends, and thus it must not start it again.
	Request.BlendInOverride = MakeSimpleTransition(0.4f);
	Request.BlendOutOverride = MakeSimpleTransition(0.4f);
	Request.bAutoBlendOut = false;
	Harness.SetRequest(Request);
	Harness.TickFor(0.2f, FSlotHarness::DefaultDeltaTime);

	CHECK_EQUAL(Harness.Env.TimelineConstructionCount, 1);
}

// ---------------------------------------------------------------------------
// Fallback behavior
// ---------------------------------------------------------------------------

TEST_CASE("FUAFOverrideAssetSlotNode.NoRequestPlaysFallback", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;
	using namespace UE::UAF::OverrideAssetSlotTests;

	FSlotHarness Harness;
	Harness.UseTestFallback();
	Harness.Build();

	for (int32 TickIndex = 0; TickIndex < 5; ++TickIndex)
	{
		Harness.Tick(FSlotHarness::DefaultDeltaTime);
		CHECK_FALSE(Harness.IsChildTransition());
	}

	// The node makes the fallback branch one time, in its constructor. It does not make the branch again
	// while there is no override.
	CHECK_EQUAL(Harness.Env.LeafConstructionCount, 1);
}

TEST_CASE("FUAFOverrideAssetSlotNode.MissingFallbackProducesSinglePose", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;
	using namespace UE::UAF::OverrideAssetSlotTests;

	// Do not connect the fallback pin
	FSlotHarness Harness;
	Harness.Build();

	const TArray<FUAFAnimOp*> AnimOps = Harness.Tick(FSlotHarness::DefaultDeltaTime);

	// A branch that gives a null pose must still leave one result on the evaluation stack
	CHECK_EQUAL(AnimOps.Num(), 1);
}

// ---------------------------------------------------------------------------
// Request handling
// ---------------------------------------------------------------------------

TEST_CASE("FUAFOverrideAssetSlotNode.NewRequestBlendsInFromFallback", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;
	using namespace UE::UAF::OverrideAssetSlotTests;

	FSlotHarness Harness;
	Harness.UseTestFallback();
	FScopedTestAssetRegistration Registration(Harness.Env);
	Harness.Build();

	// This is a plain pointer and not a reference counted pointer. If you release the last reference
	// outside an update context, the operation fails an assertion. The graph keeps this node while the
	// comparisons below need it.
	const FUAFAnimNode* FallbackNode = Harness.GetChild().GetReference();

	FTestAssetParams Params;
	Params.Duration = 10.0f;	// long enough that auto blend out cannot interfere

	FUAFOverrideAssetRequest Request;
	Request.Asset = MakeTestAsset(Harness.Env, Params);
	Request.BlendInOverride = MakeSimpleTransition(0.2f);
	Harness.SetRequest(Request);

	Harness.Tick(FSlotHarness::DefaultDeltaTime);

	REQUIRE(Harness.IsChildTransition());
	const IUAFTransitionNode* Transition = Cast<IUAFTransitionNode>(Harness.GetChild().GetReference());
	REQUIRE(Transition != nullptr);
	CHECK_EQUAL(Transition->GetSource().GetReference(), FallbackNode);
	CHECK_EQUAL(Harness.Env.TimelineConstructionCount, 1);

	// After the blend completes, the transition prunes, and the override alone controls the slot
	Harness.TickFor(0.3f, FSlotHarness::DefaultDeltaTime);
	CHECK_FALSE(Harness.IsChildTransition());
}

TEST_CASE("FUAFOverrideAssetSlotNode.RequestWithoutBlendInOverrideUsesDefaultBlendIn", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;
	using namespace UE::UAF::OverrideAssetSlotTests;

	FSlotHarness Harness;
	Harness.UseTestFallback();
	Harness.Desc.DefaultBlendIn = TInstancedStruct<FUAFTransitionDesc>::Make<FUAFInstantTransitionDesc>();
	FScopedTestAssetRegistration Registration(Harness.Env);
	Harness.Build();

	FTestAssetParams Params;
	Params.Duration = 10.0f;

	FUAFOverrideAssetRequest Request;
	Request.Asset = MakeTestAsset(Harness.Env, Params);
	REQUIRE_FALSE(Request.BlendInOverride.IsValid());
	Harness.SetRequest(Request);

	Harness.Tick(FSlotHarness::DefaultDeltaTime);

	// The instant default blend in replaced the fallback pose with the override on the same update
	CHECK_FALSE(Harness.IsChildTransition());
	CHECK_EQUAL(Harness.Env.TimelineConstructionCount, 1);
}

TEST_CASE("FUAFOverrideAssetSlotNode.BlendInOverrideReplacesDefaultBlendIn", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;
	using namespace UE::UAF::OverrideAssetSlotTests;

	FSlotHarness Harness;
	Harness.UseTestFallback();
	Harness.Desc.DefaultBlendIn = TInstancedStruct<FUAFTransitionDesc>::Make<FUAFInstantTransitionDesc>();
	FScopedTestAssetRegistration Registration(Harness.Env);
	Harness.Build();

	FTestAssetParams Params;
	Params.Duration = 10.0f;

	FUAFOverrideAssetRequest Request;
	Request.Asset = MakeTestAsset(Harness.Env, Params);
	Request.BlendInOverride = MakeSimpleTransition(0.2f);
	Harness.SetRequest(Request);

	Harness.Tick(FSlotHarness::DefaultDeltaTime);

	// The request blend is not instant, and thus the node blends
	CHECK(Harness.IsChildTransition());
}

TEST_CASE("FUAFOverrideAssetSlotNode.SameRequestIdDoesNotRetrigger", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;
	using namespace UE::UAF::OverrideAssetSlotTests;

	FSlotHarness Harness;
	Harness.UseTestFallback();
	FScopedTestAssetRegistration Registration(Harness.Env);
	Harness.Build();

	FTestAssetParams Params;
	Params.Duration = 100.0f;

	FUAFOverrideAssetRequest Request;
	Request.Asset = MakeTestAsset(Harness.Env, Params);
	Request.BlendInOverride = MakeSimpleTransition(0.0f);
	Harness.SetRequest(Request);

	Harness.Tick(FSlotHarness::DefaultDeltaTime);
	const FUAFAnimNode* OverrideNode = Harness.GetChild().GetReference();
	REQUIRE(Harness.Env.TimelineConstructionCount == 1);

	// The request stays in the variable on each update. Only a change of the identifier starts it again.
	for (int32 TickIndex = 0; TickIndex < 10; ++TickIndex)
	{
		Harness.Tick(FSlotHarness::DefaultDeltaTime);
	}

	CHECK_EQUAL(Harness.Env.TimelineConstructionCount, 1);
	CHECK_EQUAL(Harness.GetChild().GetReference(), OverrideNode);
}

TEST_CASE("FUAFOverrideAssetSlotNode.OverrideToOverrideSkipsFallback", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;
	using namespace UE::UAF::OverrideAssetSlotTests;

	FSlotHarness Harness;
	Harness.UseTestFallback();
	FScopedTestAssetRegistration Registration(Harness.Env);
	Harness.Build();

	const int32 FallbackCountAfterBuild = Harness.Env.LeafConstructionCount;

	FTestAssetParams Params;
	Params.Duration = 100.0f;

	FUAFOverrideAssetRequest Request;
	Request.Asset = MakeTestAsset(Harness.Env, Params);
	Request.BlendInOverride = MakeSimpleTransition(0.0f);
	Harness.SetRequest(Request);
	Harness.Tick(FSlotHarness::DefaultDeltaTime);

	const FUAFAnimNode* FirstOverride = Harness.GetChild().GetReference();

	Request.Asset = MakeTestAsset(Harness.Env, Params);
	Request.BlendInOverride = MakeSimpleTransition(0.2f);
	Harness.SetRequest(Request);
	Harness.Tick(FSlotHarness::DefaultDeltaTime);

	REQUIRE(Harness.IsChildTransition());
	const IUAFTransitionNode* Transition = Cast<IUAFTransitionNode>(Harness.GetChild().GetReference());
	REQUIRE(Transition != nullptr);

	// The override that stops is the source of the blend. Thus the fallback branch does not return to the
	// graph.
	CHECK_EQUAL(Transition->GetSource().GetReference(), FirstOverride);
	CHECK_EQUAL(Harness.Env.LeafConstructionCount, FallbackCountAfterBuild);
}

TEST_CASE("FUAFOverrideAssetSlotNode.UnregisteredAssetBlendsBackToFallback", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;
	using namespace UE::UAF::OverrideAssetSlotTests;

	FSlotHarness Harness;
	Harness.UseTestFallback();
	FScopedTestAssetRegistration Registration(Harness.Env);
	Harness.Build();

	FTestAssetParams Params;
	Params.Duration = 100.0f;

	FUAFOverrideAssetRequest Request;
	Request.Asset = MakeTestAsset(Harness.Env, Params);
	Request.BlendInOverride = MakeSimpleTransition(0.0f);
	Harness.SetRequest(Request);
	Harness.Tick(FSlotHarness::DefaultDeltaTime);
	REQUIRE(Harness.Env.TimelineConstructionCount == 1);

	// This class has no factory. The node must call IsAssetRegistered and must not let the factory fail its
	// own ensure. The node must also blend to the fallback pose and must not put a T-pose in the slot.
	TStrongObjectPtr<UCurveVector> UnregisteredAsset(NewObject<UCurveVector>(GetTransientPackage(), UCurveVector::StaticClass(), NAME_None, RF_Transient));

	Request.Asset = UnregisteredAsset.Get();
	Request.BlendOutOverride = MakeSimpleTransition(0.0f);
	Harness.SetRequest(Request);
	Harness.Tick(FSlotHarness::DefaultDeltaTime);

	// The node made the fallback branch again, and it made no more override nodes
	CHECK(Harness.Env.LeafConstructionCount >= 2);
	CHECK_EQUAL(Harness.Env.TimelineConstructionCount, 1);
}

TEST_CASE("FUAFOverrideAssetSlotNode.NullAssetRequestBlendsBackToFallback", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;
	using namespace UE::UAF::OverrideAssetSlotTests;

	FSlotHarness Harness;
	Harness.UseTestFallback();
	FScopedTestAssetRegistration Registration(Harness.Env);
	Harness.Build();

	FTestAssetParams Params;
	Params.Duration = 100.0f;

	FUAFOverrideAssetRequest Request;
	Request.Asset = MakeTestAsset(Harness.Env, Params);
	Request.BlendInOverride = MakeSimpleTransition(0.0f);
	// The blend that ends this override belongs to this request, and not to the request that stops it
	Request.BlendOutOverride = MakeSimpleTransition(0.0f);
	Harness.SetRequest(Request);
	Harness.Tick(FSlotHarness::DefaultDeltaTime);

	const int32 FallbackCountBeforeStop = Harness.Env.LeafConstructionCount;

	// A stop request: a new identifier that has no asset
	FUAFOverrideAssetRequest StopRequest;
	Harness.SetRequest(StopRequest);
	Harness.Tick(FSlotHarness::DefaultDeltaTime);

	CHECK_EQUAL(Harness.Env.LeafConstructionCount, FallbackCountBeforeStop + 1);
	CHECK_FALSE(Harness.IsChildTransition());
}

TEST_CASE("FUAFOverrideAssetSlotNode.StopRequestIgnoresItsOwnBlendOut", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;
	using namespace UE::UAF::OverrideAssetSlotTests;

	FSlotHarness Harness;
	Harness.UseTestFallback();
	FScopedTestAssetRegistration Registration(Harness.Env);
	Harness.Build();

	FTestAssetParams Params;
	Params.Duration = 100.0f;

	// This override ends immediately, whatever stops it
	FUAFOverrideAssetRequest Request;
	Request.Asset = MakeTestAsset(Harness.Env, Params);
	Request.BlendInOverride = MakeSimpleTransition(0.0f);
	Request.BlendOutOverride = MakeSimpleTransition(0.0f);
	Harness.SetRequest(Request);
	Harness.Tick(FSlotHarness::DefaultDeltaTime);
	REQUIRE_FALSE(Harness.IsChildTransition());

	// The stop request asks for a long blend. The node must ignore that blend, because the request plays no
	// asset. If the node used it, the slot would still hold a transition after this update.
	FUAFOverrideAssetRequest StopRequest;
	StopRequest.BlendOutOverride = MakeSimpleTransition(0.5f);
	Harness.SetRequest(StopRequest);
	Harness.Tick(FSlotHarness::DefaultDeltaTime);

	CHECK_FALSE(Harness.IsChildTransition());
}

TEST_CASE("FUAFOverrideAssetSlotNode.UnplayableRequestKeepsTheActiveBlendOut", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;
	using namespace UE::UAF::OverrideAssetSlotTests;

	FSlotHarness Harness;
	Harness.UseTestFallback();
	FScopedTestAssetRegistration Registration(Harness.Env);
	Harness.Build();

	FTestAssetParams Params;
	Params.Duration = 100.0f;

	FUAFOverrideAssetRequest Request;
	Request.Asset = MakeTestAsset(Harness.Env, Params);
	Request.BlendInOverride = MakeSimpleTransition(0.0f);
	Request.BlendOutOverride = MakeSimpleTransition(0.0f);
	Harness.SetRequest(Request);
	Harness.Tick(FSlotHarness::DefaultDeltaTime);
	REQUIRE_FALSE(Harness.IsChildTransition());

	// This request names an asset that has no factory, and thus it never plays. Its BlendOutOverride describes the
	// end of that asset. The node must not use it to stop the override that plays now.
	TStrongObjectPtr<UCurveVector> UnplayableAsset(NewObject<UCurveVector>(GetTransientPackage(), UCurveVector::StaticClass(), NAME_None, RF_Transient));

	FUAFOverrideAssetRequest UnplayableRequest;
	UnplayableRequest.Asset = UnplayableAsset.Get();
	UnplayableRequest.BlendOutOverride = MakeSimpleTransition(0.5f);
	Harness.SetRequest(UnplayableRequest);
	Harness.Tick(FSlotHarness::DefaultDeltaTime);

	CHECK_FALSE(Harness.IsChildTransition());
}

TEST_CASE("FUAFOverrideAssetSlotNode.ClearedRequestBlendsBackToFallback", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;
	using namespace UE::UAF::OverrideAssetSlotTests;

	FSlotHarness Harness;
	Harness.UseTestFallback();
	FScopedTestAssetRegistration Registration(Harness.Env);
	Harness.Build();

	FTestAssetParams Params;
	Params.Duration = 100.0f;

	FUAFOverrideAssetRequest Request;
	Request.Asset = MakeTestAsset(Harness.Env, Params);
	Request.BlendInOverride = MakeSimpleTransition(0.0f);
	Request.BlendOutOverride = MakeSimpleTransition(0.3f);
	Harness.SetRequest(Request);
	Harness.Tick(FSlotHarness::DefaultDeltaTime);

	// An identifier of zero stops the override. The node uses the blend out of the request that stops,
	// because a request with default values has no blend out of its own.
	Harness.SetRequest(FUAFOverrideAssetRequest());
	Harness.Tick(FSlotHarness::DefaultDeltaTime);

	REQUIRE(Harness.IsChildTransition());

	// The node still blends after most of the 0.3 seconds of that request. It does not use the default
	// length of 0.1 seconds.
	Harness.TickFor(0.15f, FSlotHarness::DefaultDeltaTime);
	CHECK(Harness.IsChildTransition());

	Harness.TickFor(0.25f, FSlotHarness::DefaultDeltaTime);
	CHECK_FALSE(Harness.IsChildTransition());
}

// ---------------------------------------------------------------------------
// Auto blend out
// ---------------------------------------------------------------------------

TEST_CASE("FUAFOverrideAssetSlotNode.AutoBlendOutCompletesAtAssetEnd", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;
	using namespace UE::UAF::OverrideAssetSlotTests;

	// The test uses several frame rates. Thus the times are correct for more than one update period.
	const float DeltaTime = GENERATE(1.0f / 30.0f, 1.0f / 60.0f, 1.0f / 120.0f);

	constexpr float AssetDuration = 1.0f;
	constexpr float BlendOutDuration = 0.25f;

	FSlotHarness Harness;
	Harness.UseTestFallback();
	FScopedTestAssetRegistration Registration(Harness.Env);
	Harness.Build();

	FTestAssetParams Params;
	Params.Duration = AssetDuration;

	FUAFOverrideAssetRequest Request;
	Request.Asset = MakeTestAsset(Harness.Env, Params);
	// Start the override immediately. Thus the test measures only the automatic blend out.
	Request.BlendInOverride = MakeSimpleTransition(0.0f);
	Request.BlendOutOverride = MakeSimpleTransition(BlendOutDuration);
	Request.bAutoBlendOut = true;
	Harness.SetRequest(Request);

	// The clock of the override starts at this update
	Harness.Tick(DeltaTime);
	REQUIRE_FALSE(Harness.IsChildTransition());
	const float OverrideStartTime = Harness.ElapsedTime;

	float BlendOutStartTime = -1.0f;
	float BlendOutEndTime = -1.0f;
	MeasureBlendOut(Harness, DeltaTime, OverrideStartTime, BlendOutStartTime, BlendOutEndTime);

	// The node started and completed the blend out
	REQUIRE(BlendOutStartTime >= 0.0f);
	REQUIRE(BlendOutEndTime >= 0.0f);

	// The blend started one blend length before the end, and not at the end
	CHECK(FMath::Abs(BlendOutStartTime - (AssetDuration - BlendOutDuration)) <= 2.0f * DeltaTime);

	// The blend stopped at the end of the asset and did not continue past the end. This is the behavior
	// that the test must prove.
	CHECK(FMath::Abs(BlendOutEndTime - AssetDuration) <= 2.0f * DeltaTime);
}

TEST_CASE("FUAFOverrideAssetSlotNode.InitialTimingPreservesBlendOutClock", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;
	using namespace UE::UAF::OverrideAssetSlotTests;

	const float PlayRate = GENERATE(0.5f, 1.0f, 2.0f, -0.5f, -2.0f);
	const float DeltaTime = GENERATE(1.0f / 30.0f, 1.0f / 60.0f, 1.0f / 120.0f);
	constexpr float BlendOutDuration = 0.125f;
	FSlotHarness Harness;
	Harness.UseTestFallback();
	FScopedTestAssetRegistration Registration(Harness.Env);
	Harness.Build();

	FUAFOverrideAssetRequest Request;
	Request.Asset = MakeTestAsset(Harness.Env, FTestAssetParams());
	Request.StartTime = PlayRate > 0.0f ? 0.25f : 0.75f;
	Request.PlayRate = PlayRate;
	Request.BlendInOverride = MakeSimpleTransition(0.0f);
	Request.BlendOutOverride = MakeSimpleTransition(BlendOutDuration);
	Harness.SetRequest(Request);
	Harness.Tick(DeltaTime);
	REQUIRE_FALSE(Harness.IsChildTransition());

	float BlendOutStartTime;
	float BlendOutEndTime;
	MeasureBlendOut(Harness, DeltaTime, Harness.ElapsedTime, BlendOutStartTime, BlendOutEndTime);

	const float RemainingDuration = 0.75f / FMath::Abs(PlayRate);
	REQUIRE(BlendOutStartTime >= 0.0f);
	REQUIRE(BlendOutEndTime >= 0.0f);
	CHECK(FMath::Abs(BlendOutStartTime - (RemainingDuration - BlendOutDuration)) <= 2.0f * DeltaTime);
	CHECK(FMath::Abs(BlendOutEndTime - RemainingDuration) <= 2.0f * DeltaTime);
}

TEST_CASE("FUAFOverrideAssetSlotNode.DefaultBlendOutCompletesAtAssetEnd", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;
	using namespace UE::UAF::OverrideAssetSlotTests;

	const float DeltaTime = GENERATE(1.0f / 30.0f, 1.0f / 60.0f, 1.0f / 120.0f);

	constexpr float AssetDuration = 1.0f;

	// The request gives no blend out. The node therefore uses its DefaultBlendOut. Before transitions became
	// required, that default was empty and had a length of zero. The blend out then started at the end of
	// the asset and continued past it.
	//
	// Data saved before that rule can still hold an empty DefaultBlendOut. The node then uses the default
	// transition, and the result must be the same.
	const bool bEmptyDefaultBlendOut = GENERATE(false, true);

	FSlotHarness Harness;
	Harness.UseTestFallback();
	if (bEmptyDefaultBlendOut)
	{
		Harness.Desc.DefaultBlendOut.Reset();
	}
	FScopedTestAssetRegistration Registration(Harness.Env);
	Harness.Build();

	FTestAssetParams Params;
	Params.Duration = AssetDuration;

	FUAFOverrideAssetRequest Request;
	Request.Asset = MakeTestAsset(Harness.Env, Params);
	Request.BlendInOverride = MakeSimpleTransition(0.0f);
	Request.bAutoBlendOut = true;
	Harness.SetRequest(Request);

	Harness.Tick(DeltaTime);
	REQUIRE_FALSE(Harness.IsChildTransition());
	const float OverrideStartTime = Harness.ElapsedTime;

	float BlendOutStartTime = -1.0f;
	float BlendOutEndTime = -1.0f;
	MeasureBlendOut(Harness, DeltaTime, OverrideStartTime, BlendOutStartTime, BlendOutEndTime);

	REQUIRE(BlendOutStartTime >= 0.0f);
	REQUIRE(BlendOutEndTime >= 0.0f);
	CHECK(FMath::Abs(BlendOutStartTime - (AssetDuration - DefaultTransitionDuration)) <= 2.0f * DeltaTime);
	CHECK(FMath::Abs(BlendOutEndTime - AssetDuration) <= 2.0f * DeltaTime);
}

TEST_CASE("FUAFOverrideAssetSlotNode.AutoBlendOutIgnoresLoopingAsset", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;
	using namespace UE::UAF::OverrideAssetSlotTests;

	FSlotHarness Harness;
	Harness.UseTestFallback();
	FScopedTestAssetRegistration Registration(Harness.Env);
	Harness.Build();

	const int32 FallbackCountAfterBuild = Harness.Env.LeafConstructionCount;

	FTestAssetParams Params;
	Params.Duration = 1.0f;
	Params.bLoops = true;

	FUAFOverrideAssetRequest Request;
	Request.Asset = MakeTestAsset(Harness.Env, Params);
	Request.BlendInOverride = MakeSimpleTransition(0.0f);
	Request.BlendOutOverride = MakeSimpleTransition(0.25f);
	Request.bAutoBlendOut = true;
	Harness.SetRequest(Request);
	Harness.Tick(FSlotHarness::DefaultDeltaTime);

	// An override that loops has no end. Only a new request can stop it.
	Harness.TickFor(3.0f, FSlotHarness::DefaultDeltaTime);

	CHECK_FALSE(Harness.IsChildTransition());
	CHECK_EQUAL(Harness.Env.LeafConstructionCount, FallbackCountAfterBuild);
}

TEST_CASE("FUAFOverrideAssetSlotNode.AutoBlendOutDisabledHoldsOverride", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;
	using namespace UE::UAF::OverrideAssetSlotTests;

	FSlotHarness Harness;
	Harness.UseTestFallback();
	FScopedTestAssetRegistration Registration(Harness.Env);
	Harness.Build();

	const int32 FallbackCountAfterBuild = Harness.Env.LeafConstructionCount;

	FTestAssetParams Params;
	Params.Duration = 0.5f;

	FUAFOverrideAssetRequest Request;
	Request.Asset = MakeTestAsset(Harness.Env, Params);
	Request.BlendInOverride = MakeSimpleTransition(0.0f);
	Request.BlendOutOverride = MakeSimpleTransition(0.25f);
	Request.bAutoBlendOut = false;
	Harness.SetRequest(Request);
	Harness.Tick(FSlotHarness::DefaultDeltaTime);

	// This time is much later than the end of the asset, and later than the change of bHasFinished
	Harness.TickFor(2.0f, FSlotHarness::DefaultDeltaTime);

	CHECK_FALSE(Harness.IsChildTransition());
	CHECK_EQUAL(Harness.Env.LeafConstructionCount, FallbackCountAfterBuild);
}

TEST_CASE("FUAFOverrideAssetSlotNode.ActiveOverrideIsDestroyedBeforeTheSlot", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;
	using namespace UE::UAF::OverrideAssetSlotTests;

	FSlotHarness Harness;
	Harness.UseTestFallback();
	FScopedTestAssetRegistration Registration(Harness.Env);

	{
		FUAFAnimGraphUpdateContext Context(nullptr, nullptr, Harness.GCReferences, FSlotHarness::DefaultDeltaTime);
		Harness.Root = MakeAnimNode<FTestSlotNode>(Context, Harness.Desc, &Harness.Env);
		UpdateGraph(Context, *Harness.Root);
	}

	FUAFOverrideAssetRequest Request;
	Request.StartTime = 0.25f;
	Request.PlayRate = GENERATE(1.0f, 2.0f);
	Request.Asset = MakeTestAsset(Harness.Env, FTestAssetParams());
	Request.BlendInOverride = MakeSimpleTransition(0.0f);
	Request.bAutoBlendOut = false;
	Harness.SetRequest(Request);
	Harness.TickFor(0.1f, FSlotHarness::DefaultDeltaTime);

	// The override is the only child now. The slot also holds it outside of its children.
	REQUIRE(Harness.Env.TimelineConstructionCount == 1);
	REQUIRE_FALSE(Harness.IsChildTransition());

	{
		FUAFAnimGraphUpdateContext Context(nullptr, nullptr, Harness.GCReferences, 0.0f);
		Harness.Root = nullptr;
	}

	// The slot releases its own reference in BeginDestroy, thus the override does not outlive the slot
	REQUIRE(Harness.Env.DestructionLog.Num() == 2);
	CHECK(Harness.Env.DestructionLog[0] == TEXT("~Override"));
	CHECK(Harness.Env.DestructionLog[1] == TEXT("~Slot"));
}

TEST_CASE("FUAFOverrideAssetSlotNode.UnknownDurationBlendsOutOnFinished", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;
	using namespace UE::UAF::OverrideAssetSlotTests;

	constexpr float DeltaTime = FSlotHarness::DefaultDeltaTime;
	constexpr float FinishTime = 0.4f;

	FSlotHarness Harness;
	Harness.UseTestFallback();
	FScopedTestAssetRegistration Registration(Harness.Env);
	Harness.Build();

	FTestAssetParams Params;
	Params.Duration = 1.0f;
	Params.bReportZeroDuration = true;	// stands in for a node that does not know its own length
	Params.FinishAfterTime = FinishTime;

	FUAFOverrideAssetRequest Request;
	Request.Asset = MakeTestAsset(Harness.Env, Params);
	Request.BlendInOverride = MakeSimpleTransition(0.0f);
	Request.BlendOutOverride = MakeSimpleTransition(0.25f);
	Request.bAutoBlendOut = true;
	Harness.SetRequest(Request);
	Harness.Tick(DeltaTime);

	const float OverrideStartTime = Harness.ElapsedTime;
	float BlendOutStartTime = -1.0f;

	for (int32 TickIndex = 0; TickIndex < 200; ++TickIndex)
	{
		Harness.Tick(DeltaTime);
		if (Harness.IsChildTransition())
		{
			BlendOutStartTime = Harness.ElapsedTime - OverrideStartTime;
			break;
		}
	}

	// The node has no length for its calculation. It therefore waits until the asset is complete. The blend
	// then continues past the end of the asset by one blend length.
	REQUIRE(BlendOutStartTime >= 0.0f);
	CHECK(FMath::Abs(BlendOutStartTime - FinishTime) <= 2.0f * DeltaTime);
}

TEST_CASE("FUAFOverrideAssetSlotNode.NoTimelineOverrideIsPersistent", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;
	using namespace UE::UAF::OverrideAssetSlotTests;

	FSlotHarness Harness;
	Harness.UseTestFallback();
	FScopedTestAssetRegistration Registration(Harness.Env);
	Harness.Build();

	const int32 FallbackCountAfterBuild = Harness.Env.LeafConstructionCount;

	FTestAssetParams Params;
	Params.bHasTimeline = false;

	FUAFOverrideAssetRequest Request;
	Request.StartTime = 0.25f;
	Request.PlayRate = GENERATE(1.0f, 2.0f);
	Request.Asset = MakeTestAsset(Harness.Env, Params);
	Request.BlendInOverride = MakeSimpleTransition(0.0f);
	Request.BlendOutOverride = MakeSimpleTransition(0.25f);
	Request.bAutoBlendOut = true;
	Harness.SetRequest(Request);
	Harness.Tick(FSlotHarness::DefaultDeltaTime);

	// The node has no timeline for its calculation. The override continues until a new request stops it.
	Harness.TickFor(2.0f, FSlotHarness::DefaultDeltaTime);

	CHECK_FALSE(Harness.IsChildTransition());
	CHECK_EQUAL(Harness.Env.LeafConstructionCount, FallbackCountAfterBuild + 1);
}

// ---------------------------------------------------------------------------
// Garbage collection
// ---------------------------------------------------------------------------

TEST_CASE("FUAFOverrideAssetSlotNode.AddReferencedObjectsCoversRequest", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;
	using namespace UE::UAF::OverrideAssetSlotTests;

	FSlotHarness Harness;
	Harness.UseTestFallback();
	FScopedTestAssetRegistration Registration(Harness.Env);
	Harness.Build();

	FTestAssetParams Params;
	Params.Duration = 100.0f;
	UCurveFloat* Asset = MakeTestAsset(Harness.Env, Params);

	// A blend profile transition holds an object reference in the instanced structure. The collector reaches
	// that reference only through the AddStructReferencedObjects function of FInstancedStruct, and thus this
	// object tests a different path from the Asset member below.
	TStrongObjectPtr<UUAFBlendProfile> BlendProfile(NewObject<UUAFBlendProfile>(GetTransientPackage(), UUAFBlendProfile::StaticClass(), NAME_None, RF_Transient));

	FUAFBlendProfileTransitionDesc BlendOutDesc;
	BlendOutDesc.Duration = 0.2f;
	BlendOutDesc.BlendProfile.SetConstantValue(BlendProfile.Get());

	FUAFOverrideAssetRequest Request;
	Request.Asset = Asset;
	Request.BlendInOverride = MakeSimpleTransition(0.0f);
	Request.BlendOutOverride = TInstancedStruct<FUAFTransitionDesc>::Make<FUAFBlendProfileTransitionDesc>(BlendOutDesc);
	Harness.SetRequest(Request);
	Harness.Tick(FSlotHarness::DefaultDeltaTime);

	// The node keeps a copy of the request, and thus the copy must also keep the blend profile
	REQUIRE(Request.BlendOutOverride.Get<FUAFBlendProfileTransitionDesc>().BlendProfile.GetConstantValue() == BlendProfile.Get());

	FRecordingReferenceCollector Collector;
	FUAFOverrideAssetSlotNode::AddReferencedObjects(Harness.Root.GetReference(), Collector);

	// The Asset member is a direct TObjectPtr, and the normal property walk finds it
	CHECK(Collector.Contains(Asset));

	// The blend profile is inside the instanced structure. AddPropertyReferences alone does not find it, and
	// therefore this check fails if AddReferencedObjects stops using the WithStructARO function.
	CHECK(Collector.Contains(BlendProfile.Get()));
}
