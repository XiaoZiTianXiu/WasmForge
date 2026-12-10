// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "CoreMinimal.h"
#include "TestHarness.h"

#include "Curves/CurveLinearColor.h"
#include "UAFAnimNodeTests.h"
#include "UAF/AnimNodeCore/UAFAnimNode.h"
#include "UAF/AnimNodeCore/UAFAnimNodeFactory.h"
#include "UAF/AnimNodeCore/UAFAnimNodeReferenceCollector.h"
#include "UAF/AnimNodeCore/UAFAnimNodeUpdate.h"
#include "UAF/AnimNodes/IUAFAnimNodeTimeline.h"
#include "UAF/AnimNodes/UAFAssetPlayerNode.h"
#include "UAF/AnimNodes/UAFInstantTransitionDesc.h"

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <limits>

namespace UE::UAF::AssetPlayerTests
{
	// The factory reads InitialTime, and each test examines the counts and the clock of each asset's node
	struct FTestEnv
	{
		float InitialTime = 0.25f;
		int32 TimelineConstructionCount = 0;
		int32 TimelineInitCount = 0;
		TMap<const UObject*, float> TimeByAsset;
	};

	// Stands in for an asset player: advances its own clock by the delta time it receives
	class FTestTimelineNode : public FUAFAnimNode, public IUAFAnimNodeTimeline
	{
	public:
		FTestTimelineNode(FUAFAnimGraphUpdateContext& Context, const UObject* InAsset, FTestEnv* InEnv)
			: FUAFAnimNode(Context)
			, Asset(InAsset)
			, Env(InEnv)
			, CurrentTime(InEnv->InitialTime)
		{
			InitializeAs<FTestTimelineNode>(Context);
			SetPostAnimOp(&PostOp);
			++Env->TimelineConstructionCount;
		}

		// IUAFAnimNodeTimeline impl
		virtual void GetTimelineState(FUAFAnimNodeTimelineState& OutTimelineState) const override
		{
			OutTimelineState.CurrentTime = CurrentTime;
			OutTimelineState.Duration = 4.0f;
		}

		virtual void SetTimelineInitParams(const FUAFAnimNodeTimelineInitParams& InitParams) override
		{
			REQUIRE(InitParams.Type == EUAFAnimNodeTimelineInitType::Time);
			CurrentTime = InitParams.Offset;
			++Env->TimelineInitCount;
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
			Env->TimeByAsset.Add(Asset, CurrentTime);
		}

	private:
		Tests::FUAFDummyPostAnimOp PostOp;
		const UObject* Asset = nullptr;
		FTestEnv* Env = nullptr;
		float CurrentTime = 0.0f;
	};

	// Registers the test asset class with the anim node factory for one test. The Override Asset Slot tests
	// register UCurveFloat and need UCurveVector unregistered, so these tests use UCurveLinearColor.
	struct FScopedTestAssetRegistration
	{
		explicit FScopedTestAssetRegistration(FTestEnv& InEnv)
		{
			FTestEnv* EnvPtr = &InEnv;
			RegisteredPath = FUAFAnimNodeFactory::RegisterAsset(UCurveLinearColor::StaticClass(),
				[EnvPtr](UObject* Object, FUAFAnimGraphUpdateContext& Context) -> FUAFAnimNodePtr
				{
					return MakeAnimNode<FTestTimelineNode>(Context, Object, EnvPtr);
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

	// Updates an asset player graph. VariablesOwner is null, so the bindable fields use their constants.
	struct FAssetPlayerHarness
	{
		FTestEnv Env;
		FUAFAssetPlayerNodeDesc Desc;
		FUAFAnimNodeReferenceCollector GCReferences;
		FUAFAnimNodePtr Root;

		FAssetPlayerHarness()
		{
			Desc.Transition = TInstancedStruct<FUAFTransitionDesc>::Make<FUAFInstantTransitionDesc>();
		}

		~FAssetPlayerHarness()
		{
			// Releasing the last node reference needs a live update context
			if (Root.IsValid())
			{
				FUAFAnimGraphUpdateContext Context(nullptr, nullptr, GCReferences, 0.0f);
				Root = nullptr;
			}
		}

		UCurveLinearColor* MakeAsset() const
		{
			return NewObject<UCurveLinearColor>(GetTransientPackage(), UCurveLinearColor::StaticClass(), NAME_None, RF_Transient);
		}

		// Makes the graph through the desc, which gives the asset's node directly when Asset has no binding
		void BuildFromDesc()
		{
			FUAFAnimGraphUpdateContext Context(nullptr, nullptr, GCReferences, 0.0f);
			Root = Desc.CreateInstance(Context);
			REQUIRE(Root.IsValid());
		}

		// Makes the blend stack instance that a bound Asset gets, so a test can change the asset it reads
		void BuildBlendStack()
		{
			FUAFAnimGraphUpdateContext Context(nullptr, nullptr, GCReferences, 0.0f);
			Root = MakeAnimNode<FUAFAssetPlayerNode>(Context, Desc);
			REQUIRE(Root.IsValid());
		}

		void Tick(float DeltaTime)
		{
			FUAFAnimGraphUpdateContext Context(nullptr, nullptr, GCReferences, DeltaTime);
			UpdateGraph(Context, *Root);
		}

		static constexpr float DefaultDeltaTime = 1.0f / 60.0f;
	};
}

TEST_CASE("FUAFAssetPlayerNodeDesc.DefaultTimingChangesNothing", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;
	using namespace UE::UAF::AssetPlayerTests;

	const FUAFAssetPlayerNodeDesc Desc;
	CHECK_EQUAL(Desc.StartTime.GetConstantValue(), 0.0f);

	FAssetPlayerHarness Harness;
	FScopedTestAssetRegistration Registration(Harness.Env);
	UCurveLinearColor* Asset = Harness.MakeAsset();
	Harness.Desc.Asset.SetConstantValue(Asset);
	Harness.BuildFromDesc();
	Harness.Tick(FAssetPlayerHarness::DefaultDeltaTime);

	CHECK_EQUAL(Harness.Env.TimelineInitCount, 0);
	CHECK(FMath::IsNearlyEqual(Harness.Env.TimeByAsset.FindChecked(Asset), Harness.Env.InitialTime + FAssetPlayerHarness::DefaultDeltaTime, UE_KINDA_SMALL_NUMBER));
}

TEST_CASE("FUAFAssetPlayerNodeDesc.StartTimeUsesAssetSeconds", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;
	using namespace UE::UAF::AssetPlayerTests;

	const float StartTime = GENERATE(0.0f, 0.75f);
	constexpr float DeltaTime = FAssetPlayerHarness::DefaultDeltaTime;

	FAssetPlayerHarness Harness;
	FScopedTestAssetRegistration Registration(Harness.Env);
	UCurveLinearColor* Asset = Harness.MakeAsset();
	Harness.Desc.Asset.SetConstantValue(Asset);
	Harness.Desc.StartTime.SetConstantValue(StartTime);
	Harness.BuildFromDesc();

	const float InitialTime = StartTime == 0.0f ? Harness.Env.InitialTime : StartTime;
	for (int32 TickIndex = 1; TickIndex <= 3; ++TickIndex)
	{
		Harness.Tick(DeltaTime);
		CHECK(FMath::IsNearlyEqual(Harness.Env.TimeByAsset.FindChecked(Asset), InitialTime + TickIndex * DeltaTime, UE_KINDA_SMALL_NUMBER));
	}

	CHECK_EQUAL(Harness.Env.TimelineConstructionCount, 1);
	const int32 ExpectedInitCount = StartTime == 0.0f ? 0 : 1;
	CHECK_EQUAL(Harness.Env.TimelineInitCount, ExpectedInitCount);
}

TEST_CASE("FUAFAssetPlayerNodeDesc.NonFiniteStartTimePlaysTheNullPose", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;
	using namespace UE::UAF::AssetPlayerTests;

	const float InvalidValue = GENERATE(std::numeric_limits<float>::infinity(), std::numeric_limits<float>::quiet_NaN());

	FAssetPlayerHarness Harness;
	FScopedTestAssetRegistration Registration(Harness.Env);
	Harness.Desc.Asset.SetConstantValue(Harness.MakeAsset());
	Harness.Desc.StartTime.SetConstantValue(InvalidValue);
	Harness.BuildFromDesc();
	Harness.Tick(FAssetPlayerHarness::DefaultDeltaTime);

	CHECK_EQUAL(Harness.Env.TimelineConstructionCount, 0);
	CHECK_EQUAL(Harness.Root->GetNumChildren(), 0);
}

TEST_CASE("FUAFAssetPlayerNode.EachNewAssetStartsAtTheStartTime", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;
	using namespace UE::UAF::AssetPlayerTests;

	constexpr float DeltaTime = FAssetPlayerHarness::DefaultDeltaTime;
	FAssetPlayerHarness Harness;
	FScopedTestAssetRegistration Registration(Harness.Env);
	UCurveLinearColor* FirstAsset = Harness.MakeAsset();
	UCurveLinearColor* SecondAsset = Harness.MakeAsset();
	Harness.Desc.Asset.SetConstantValue(FirstAsset);
	Harness.Desc.StartTime.SetConstantValue(0.5f);
	Harness.BuildBlendStack();
	Harness.Tick(DeltaTime);
	Harness.Tick(DeltaTime);

	CHECK_EQUAL(Harness.Env.TimelineConstructionCount, 1);
	CHECK(FMath::IsNearlyEqual(Harness.Env.TimeByAsset.FindChecked(FirstAsset), 0.5f + 2.0f * DeltaTime, UE_KINDA_SMALL_NUMBER));

	// The instance holds the desc by reference, so the next update reads the new asset
	Harness.Desc.Asset.SetConstantValue(SecondAsset);
	Harness.Tick(DeltaTime);

	CHECK_EQUAL(Harness.Env.TimelineConstructionCount, 2);
	CHECK_EQUAL(Harness.Env.TimelineInitCount, 2);
	CHECK(FMath::IsNearlyEqual(Harness.Env.TimeByAsset.FindChecked(SecondAsset), 0.5f + DeltaTime, UE_KINDA_SMALL_NUMBER));
}
