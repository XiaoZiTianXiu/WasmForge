// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "TestHarness.h"

#include "AnimDatabaseFrameAttribute.h"
#include "AnimDatabasePose.h"
#include "AnimOps/UAFLoadAnimDatabasePoseAnimOp.h"
#include "Animation/AnimNotifies/AnimNotify.h"
#include "Animation/AnimNotifies/AnimNotifyState.h"
#include "Notify/UAFAnimNotify.h"
#include "UAF/AnimOpCore/UAFAnimOpNotifyEvaluator.h"
#include "UObject/Package.h"

#include <catch2/catch_test_macros.hpp>

namespace UE::UAF::Tests::LoadAnimDatabasePoseNotifies
{
	static const FName EventAttributeName = TEXT("TestEvent");
	static const FName BoolAttributeName = TEXT("TestBool");

	// Delta time the op is given, which the event crossing test is relative to
	static constexpr float TestDeltaTime = 0.1f;

	// A single frame pose with one Event attribute and one Bool attribute, along with the previous frame's copy of it
	struct FPoseFixture
	{
		static constexpr int32 EventAttributeIdx = 0;
		static constexpr int32 BoolAttributeIdx = 1;

		TSharedRef<UE::AnimDatabase::FPoseData> PoseData = MakeShared<UE::AnimDatabase::FPoseData>();
		TSharedRef<UE::AnimDatabase::FPoseData> PrevPoseData = MakeShared<UE::AnimDatabase::FPoseData>();

		FPoseFixture()
		{
			const EAnimDatabaseAttributeType AttributeTypes[] = { EAnimDatabaseAttributeType::Event, EAnimDatabaseAttributeType::Bool };
			const FName AttributeNames[] = { EventAttributeName, BoolAttributeName };

			for (const TSharedRef<UE::AnimDatabase::FPoseData>& Pose : { PoseData, PrevPoseData })
			{
				Pose->Resize(1, 1,
					TLearningArrayView<1, const EAnimDatabaseAttributeType>(AttributeTypes, 2),
					TLearningArrayView<1, const FName>(AttributeNames, 2));

				Pose->AttributeData.View().SetAttributeActive(0, EventAttributeIdx, true);
				Pose->AttributeData.View().SetAttributeActive(0, BoolAttributeIdx, true);
				Pose->AttributeData.View().SetBool(0, BoolAttributeIdx, false);
			}

			// Leave the event far enough ahead that it is never reached unless a test asks for it
			SetTimeUntilEvent(1.0f, 1.0f - TestDeltaTime);
		}

		// Sets the predicted time until the event on the previous and current frames
		void SetTimeUntilEvent(float PrevTimeUntilEvent, float CurrTimeUntilEvent)
		{
			PrevPoseData->AttributeData.View().SetEvent(0, EventAttributeIdx, true, PrevTimeUntilEvent);
			PoseData->AttributeData.View().SetEvent(0, EventAttributeIdx, true, CurrTimeUntilEvent);
		}

		// Sets the value of the attribute the notify state is output from
		void SetBool(bool bValue)
		{
			PoseData->AttributeData.View().SetBool(0, BoolAttributeIdx, bValue);
		}

		// Sets whether the attributes the outputs read are present in the pose at all
		void SetAttributesActive(bool bActive)
		{
			for (const TSharedRef<UE::AnimDatabase::FPoseData>& Pose : { PoseData, PrevPoseData })
			{
				Pose->AttributeData.View().SetAttributeActive(0, EventAttributeIdx, bActive);
				Pose->AttributeData.View().SetAttributeActive(0, BoolAttributeIdx, bActive);
			}
		}
	};

	// An op wired up to a pose, with one notify output and one notify state output
	struct FAnimOpFixture
	{
		FPoseFixture Pose;
		TUniquePtr<FUAFLoadAnimDatabasePoseAnimOp> Op = MakeUnique<FUAFLoadAnimDatabasePoseAnimOp>();

		explicit FAnimOpFixture(
			TSubclassOf<UUAFAnimNotify> NotifyClass = UUAFAnimNotify::StaticClass(),
			TSubclassOf<UUAFAnimNotifyState> NotifyStateClass = UUAFAnimNotifyState::StaticClass())
		{
			Op->SetPoseData(Pose.PoseData, {}, {});
			Op->SetPrevPoseData(Pose.PrevPoseData);
			Op->SetDeltaTime(TestDeltaTime);

			SetOutputs(NotifyClass, NotifyStateClass);
		}

		// Rebuilds the notify output tables, which rebuilds the notify events the op emits
		void SetOutputs(TSubclassOf<UUAFAnimNotify> NotifyClass, TSubclassOf<UUAFAnimNotifyState> NotifyStateClass)
		{
			FUAFAnimDatabasePoseAnimNotifyOutput NotifyOutput;
			NotifyOutput.AttributeName = EventAttributeName;
			NotifyOutput.AnimNotify = NotifyClass;

			FUAFAnimDatabasePoseAnimNotifyStateOutput NotifyStateOutput;
			NotifyStateOutput.AttributeName = BoolAttributeName;
			NotifyStateOutput.AnimNotifyState = NotifyStateClass;

			Op->SetAnimNotifyOutputs(MakeArrayView(&NotifyOutput, 1), MakeArrayView(&NotifyStateOutput, 1));
		}
	};

	// Collects the notifies produced by an op. Outlives the op in the lifetime tests, exactly as the dispatcher does.
	struct FNotifyEvaluation
	{
		// Stands in for the object hosting the anim graph. Only needs to be a live UObject, since the notify
		// references it is given are only valid while their source object is.
		UObject* HostObject = GetTransientPackage();

		FUAFNotifyEvaluationResult Result;

		void Run(FUAFLoadAnimDatabasePoseAnimOp& Op)
		{
			Result.Notifies.Reset();

			FUAFAnimOpNotifyEvaluator Evaluator(HostObject, Result);
			Op.EvaluateNotifies(Evaluator);
		}
	};
}

using namespace UE::UAF;
using namespace UE::UAF::Tests::LoadAnimDatabasePoseNotifies;

TEST_CASE("FUAFLoadAnimDatabasePoseAnimOp.OutputsAnimNotifyWhenEventIsReached", "[UAF][UAFAnimGen][unit][MustPass]")
{
	FNotifyEvaluation Evaluation;
	FAnimOpFixture Fixture;
	Fixture.Op->SetCapturedNotifyState(0.25f, /*bIsBlendingOut*/ true);

	// The event is still ahead of us
	Fixture.Pose.SetTimeUntilEvent(0.3f, 0.2f);
	Evaluation.Run(*Fixture.Op);
	CHECK(Evaluation.Result.Notifies.IsEmpty());

	// The event is reached between the previous frame and this one
	Fixture.Pose.SetTimeUntilEvent(0.05f, -0.05f);
	Evaluation.Run(*Fixture.Op);
	REQUIRE(Evaluation.Result.Notifies.Num() == 1);

	const FUAFNotifyDispatchEntry& Entry = Evaluation.Result.Notifies[0];

	const FAnimNotifyEvent* NotifyEvent = Entry.Ref.GetNotify();
	REQUIRE(NotifyEvent != nullptr);

	// The notify we output is the class default object of the provided class
	CHECK(NotifyEvent->Notify.Get() == UUAFAnimNotify::StaticClass()->GetDefaultObject());
	CHECK(NotifyEvent->NotifyName == EventAttributeName);

	// The captured update state is stamped onto the entry for the dispatcher to filter on
	CHECK(Entry.Weight == 0.25f);
	CHECK(Entry.bIsBlendingOut);
	CHECK(Entry.Source.IsValid());
}

TEST_CASE("FUAFLoadAnimDatabasePoseAnimOp.OutputsAnimNotifyStateWhileAttributeIsSet", "[UAF][UAFAnimGen][unit][MustPass]")
{
	FNotifyEvaluation Evaluation;
	FAnimOpFixture Fixture;

	// Nothing is output while the attribute is unset
	Evaluation.Run(*Fixture.Op);
	CHECK(Evaluation.Result.Notifies.IsEmpty());

	Fixture.Pose.SetBool(true);
	Evaluation.Run(*Fixture.Op);
	REQUIRE(Evaluation.Result.Notifies.Num() == 1);

	const FAnimNotifyEvent* NotifyEvent = Evaluation.Result.Notifies[0].Ref.GetNotify();
	REQUIRE(NotifyEvent != nullptr);
	CHECK(NotifyEvent->NotifyStateClass.Get() == UUAFAnimNotifyState::StaticClass()->GetDefaultObject());
	CHECK(NotifyEvent->NotifyName == BoolAttributeName);

	// The span is re-output every frame it is active, from the same event, so that the dispatcher can
	// match it against the one it kept from the previous frame
	Evaluation.Run(*Fixture.Op);
	REQUIRE(Evaluation.Result.Notifies.Num() == 1);
	CHECK(Evaluation.Result.Notifies[0].Ref.GetNotify() == NotifyEvent);

	// The span ends when the attribute is unset
	Fixture.Pose.SetBool(false);
	Evaluation.Run(*Fixture.Op);
	CHECK(Evaluation.Result.Notifies.IsEmpty());
}

TEST_CASE("FUAFLoadAnimDatabasePoseAnimOp.NotifyEventsOutliveTheAnimOp", "[UAF][UAFAnimGen][unit][MustPass]")
{
	// The dispatcher holds onto dispatched entries after the node and its op are gone, and dereferences
	// them a frame later to end notify states, so the entries have to outlive the op which produced them.
	FNotifyEvaluation Evaluation;

	TWeakPtr<INotifyDispatchSource> WeakSource;
	const FAnimNotifyEvent* NotifyEvent = nullptr;

	{
		FAnimOpFixture Fixture;
		Fixture.Pose.SetBool(true);

		Evaluation.Run(*Fixture.Op);
		REQUIRE(Evaluation.Result.Notifies.Num() == 1);

		WeakSource = Evaluation.Result.Notifies[0].Source;
		NotifyEvent = Evaluation.Result.Notifies[0].Ref.GetNotify();

		REQUIRE(WeakSource.IsValid());
		REQUIRE(NotifyEvent != nullptr);
	}

	// The op is gone, but the dispatched entry still owns the events it was given
	CHECK(WeakSource.IsValid());
	REQUIRE(Evaluation.Result.Notifies[0].Ref.GetNotify() == NotifyEvent);
	CHECK(NotifyEvent->NotifyName == BoolAttributeName);
	CHECK(NotifyEvent->NotifyStateClass.Get() == UUAFAnimNotifyState::StaticClass()->GetDefaultObject());

	// Releasing the last dispatched entry releases them
	Evaluation.Result.Notifies.Reset();
	CHECK(!WeakSource.IsValid());
}

TEST_CASE("FUAFLoadAnimDatabasePoseAnimOp.RebuildingOutputsKeepsDispatchedNotifyEventsAlive", "[UAF][UAFAnimGen][unit][MustPass]")
{
	FNotifyEvaluation FirstEvaluation;
	FAnimOpFixture Fixture;
	Fixture.Pose.SetBool(true);

	FirstEvaluation.Run(*Fixture.Op);
	REQUIRE(FirstEvaluation.Result.Notifies.Num() == 1);

	TWeakPtr<INotifyDispatchSource> WeakSource = FirstEvaluation.Result.Notifies[0].Source;
	const FAnimNotifyEvent* NotifyEvent = FirstEvaluation.Result.Notifies[0].Ref.GetNotify();
	REQUIRE(WeakSource.IsValid());
	REQUIRE(NotifyEvent != nullptr);

	// Setting the tables again builds a fresh set of events and releases the op's reference to the old ones
	Fixture.SetOutputs(UUAFAnimNotify::StaticClass(), UUAFAnimNotifyState::StaticClass());

	CHECK(WeakSource.IsValid());
	REQUIRE(FirstEvaluation.Result.Notifies[0].Ref.GetNotify() == NotifyEvent);
	CHECK(NotifyEvent->NotifyStateClass.Get() == UUAFAnimNotifyState::StaticClass()->GetDefaultObject());

	// What the op outputs now comes from the new set of events
	FNotifyEvaluation SecondEvaluation;
	SecondEvaluation.Run(*Fixture.Op);
	REQUIRE(SecondEvaluation.Result.Notifies.Num() == 1);

	const FAnimNotifyEvent* RebuiltNotifyEvent = SecondEvaluation.Result.Notifies[0].Ref.GetNotify();
	REQUIRE(RebuiltNotifyEvent != nullptr);
	CHECK(RebuiltNotifyEvent != NotifyEvent);
	CHECK(RebuiltNotifyEvent->NotifyStateClass.Get() == UUAFAnimNotifyState::StaticClass()->GetDefaultObject());
	CHECK(SecondEvaluation.Result.Notifies[0].Source != FirstEvaluation.Result.Notifies[0].Source);

	// Only the entries dispatched from the old set are keeping it alive
	FirstEvaluation.Result.Notifies.Reset();
	CHECK(!WeakSource.IsValid());
}

TEST_CASE("FUAFLoadAnimDatabasePoseAnimOp.OutputsNothingWhileTheAttributesAreInactive", "[UAF][UAFAnimGen][unit][MustPass]")
{
	// The controller node clears its pose data back to the default pose on frames where it cannot run, which
	// leaves every attribute inactive. Until it runs again nothing should be output from what it left behind.
	FNotifyEvaluation Evaluation;
	FAnimOpFixture Fixture;
	Fixture.Pose.SetBool(true);
	Fixture.Pose.SetTimeUntilEvent(0.05f, -0.05f);

	// Both the event and the notify state are reported while the pose holds them
	Evaluation.Run(*Fixture.Op);
	CHECK(Evaluation.Result.Notifies.Num() == 2);

	Fixture.Pose.SetAttributesActive(false);

	Evaluation.Run(*Fixture.Op);
	CHECK(Evaluation.Result.Notifies.IsEmpty());
}

TEST_CASE("FUAFLoadAnimDatabasePoseAnimOp.OutputsNothingWithoutNotifyOutputs", "[UAF][UAFAnimGen][unit][MustPass]")
{
	FNotifyEvaluation Evaluation;
	FAnimOpFixture Fixture;
	Fixture.Pose.SetBool(true);
	Fixture.Pose.SetTimeUntilEvent(0.05f, -0.05f);

	// No tables at all, so no events are built and nothing can be output
	Fixture.Op->SetAnimNotifyOutputs({}, {});

	Evaluation.Run(*Fixture.Op);
	CHECK(Evaluation.Result.Notifies.IsEmpty());
}

TEST_CASE("FUAFLoadAnimDatabasePoseAnimOp.IgnoresNotifyOutputsWithoutAClass", "[UAF][UAFAnimGen][unit][MustPass]")
{
	FNotifyEvaluation Evaluation;
	FAnimOpFixture Fixture(nullptr, nullptr);
	Fixture.Pose.SetBool(true);
	Fixture.Pose.SetTimeUntilEvent(0.05f, -0.05f);

	// Both outputs would otherwise fire, but neither has a class to output
	Evaluation.Run(*Fixture.Op);
	CHECK(Evaluation.Result.Notifies.IsEmpty());
}
