// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AnimationWarpingLibrary.h"
#include "Animation/AnimComposite.h"
#include "Animation/AnimCurveTypes.h"
#include "Animation/AnimMontage.h"
#include "UObject/Package.h"
#include "UObject/UnrealType.h"

#if WITH_EDITOR
#include "Animation/AnimData/IAnimationDataController.h"
#endif // WITH_EDITOR

#include "TestHarness.h"

namespace UE::AnimationWarping::Tests
{

// Builds transient animations and composites for UAnimationWarpingLibrary::GetCurveValueFromAnimation.
// A transient Composite with curve keys stands in for an AnimSequence.
struct FCurveValueFixture
{
	const FName CurveName = TEXT("TestCurve");

	// Editor builds read curves from the animation's data model when it has one, other builds read RawCurveData.
	// RawCurveData is protected and its authoring API is editor only, so outside the editor the curve is written through reflection.
	void AddLinearCurve(UAnimSequenceBase* Animation, FName InCurveName, float ValueAtStart, float ValueAtEnd) const
	{
#if WITH_EDITOR
		if (Animation->IsDataModelValid())
		{
			IAnimationDataController& Controller = Animation->GetController();
			const FAnimationCurveIdentifier CurveId(InCurveName, ERawCurveTrackTypes::RCT_Float);
			REQUIRE(Controller.AddCurve(CurveId, AACF_DefaultCurve, false));
			REQUIRE(Controller.SetCurveKeys(CurveId, { FRichCurveKey(0.0f, ValueAtStart), FRichCurveKey(1.0f, ValueAtEnd) }, false));
			return;
		}
#endif // WITH_EDITOR

		const FStructProperty* RawCurveDataProperty = FindFProperty<FStructProperty>(UAnimSequenceBase::StaticClass(), TEXT("RawCurveData"));
		REQUIRE(RawCurveDataProperty != nullptr);

		FRawCurveTracks* RawCurveData = RawCurveDataProperty->ContainerPtrToValuePtr<FRawCurveTracks>(Animation);
		FFloatCurve& Curve = RawCurveData->FloatCurves.Emplace_GetRef(InCurveName, AACF_DefaultCurve);
		Curve.UpdateOrAddKey(ValueAtStart, 0.0f);
		Curve.UpdateOrAddKey(ValueAtEnd, 1.0f);
	}

	UAnimComposite* MakeAnimationWithLinearCurve(FName InCurveName, float ValueAtStart, float ValueAtEnd) const
	{
		UAnimComposite* Animation = MakeEmptyComposite();
		AddLinearCurve(Animation, InCurveName, ValueAtStart, ValueAtEnd);
		return Animation;
	}

	UAnimComposite* MakeEmptyComposite() const
	{
		return NewObject<UAnimComposite>(GetTransientPackage(), NAME_None, RF_Transient);
	}

	// One second segment sampling the whole first second of Animation.
	FAnimSegment MakeSegment(UAnimSequenceBase* Animation, float StartPos) const
	{
		FAnimSegment Segment;
		Segment.SetAnimReference(Animation);
		Segment.StartPos = StartPos;
		Segment.AnimStartTime = 0.0f;
		Segment.AnimEndTime = 1.0f;
		return Segment;
	}

	// Two one second segments: the first samples a curve from 0 to 1, the second from 10 to 20.
	void AddTwoSegments(FAnimTrack& AnimTrack) const
	{
		AnimTrack.AnimSegments.Add(MakeSegment(MakeAnimationWithLinearCurve(CurveName, 0.0f, 1.0f), 0.0f));
		AnimTrack.AnimSegments.Add(MakeSegment(MakeAnimationWithLinearCurve(CurveName, 10.0f, 20.0f), 1.0f));
	}

	UAnimComposite* MakeTwoSegmentComposite() const
	{
		UAnimComposite* Composite = MakeEmptyComposite();
		AddTwoSegments(Composite->AnimationTrack);
		return Composite;
	}
};

TEST_CASE_METHOD(FCurveValueFixture,
	"Animation::Warping::Library::GetCurveValueFromAnimation::NullAnimation",
	"[AnimationWarping][Library]")
{
	float Value = -1.0f;
	CHECK_FALSE(UAnimationWarpingLibrary::GetCurveValueFromAnimation(nullptr, CurveName, 0.5f, Value));
	CHECK(Value == 0.0f);
}

TEST_CASE_METHOD(FCurveValueFixture,
	"Animation::Warping::Library::GetCurveValueFromAnimation::DirectCurve",
	"[AnimationWarping][Library]")
{
	const UAnimComposite* Animation = MakeAnimationWithLinearCurve(CurveName, 0.0f, 1.0f);

	float Value = 0.0f;
	CHECK(UAnimationWarpingLibrary::GetCurveValueFromAnimation(Animation, CurveName, 0.25f, Value));
	CHECK(FMath::IsNearlyEqual(Value, 0.25f));
}

TEST_CASE_METHOD(FCurveValueFixture,
	"Animation::Warping::Library::GetCurveValueFromAnimation::CompositeFirstSegment",
	"[AnimationWarping][Library]")
{
	const UAnimComposite* Composite = MakeTwoSegmentComposite();

	float Value = 0.0f;
	CHECK(UAnimationWarpingLibrary::GetCurveValueFromAnimation(Composite, CurveName, 0.25f, Value));
	CHECK(FMath::IsNearlyEqual(Value, 0.25f));
}

TEST_CASE_METHOD(FCurveValueFixture,
	"Animation::Warping::Library::GetCurveValueFromAnimation::CompositeSecondSegment",
	"[AnimationWarping][Library]")
{
	const UAnimComposite* Composite = MakeTwoSegmentComposite();

	float Value = 0.0f;
	CHECK(UAnimationWarpingLibrary::GetCurveValueFromAnimation(Composite, CurveName, 1.5f, Value));
	CHECK(FMath::IsNearlyEqual(Value, 15.0f));
}

TEST_CASE_METHOD(FCurveValueFixture,
	"Animation::Warping::Library::GetCurveValueFromAnimation::CompositeSegmentBoundary",
	"[AnimationWarping][Library]")
{
	const UAnimComposite* Composite = MakeTwoSegmentComposite();

	// Segments are searched from the back, so the segment starting at the boundary wins.
	float Value = 0.0f;
	CHECK(UAnimationWarpingLibrary::GetCurveValueFromAnimation(Composite, CurveName, 1.0f, Value));
	CHECK(FMath::IsNearlyEqual(Value, 10.0f));
}

TEST_CASE_METHOD(FCurveValueFixture,
	"Animation::Warping::Library::GetCurveValueFromAnimation::CompositeSegmentTimeConversion",
	"[AnimationWarping][Library]")
{
	UAnimComposite* Composite = MakeEmptyComposite();
	FAnimSegment Segment = MakeSegment(MakeAnimationWithLinearCurve(CurveName, 0.0f, 1.0f), 1.0f);
	Segment.AnimStartTime = 0.5f;
	Segment.AnimPlayRate = 2.0f;
	Composite->AnimationTrack.AnimSegments.Add(Segment);

	// 0.125s into the segment at twice the speed, offset by AnimStartTime.
	float Value = 0.0f;
	CHECK(UAnimationWarpingLibrary::GetCurveValueFromAnimation(Composite, CurveName, 1.125f, Value));
	CHECK(FMath::IsNearlyEqual(Value, 0.75f));
}

TEST_CASE_METHOD(FCurveValueFixture,
	"Animation::Warping::Library::GetCurveValueFromAnimation::CompositeCurveOverridesSegment",
	"[AnimationWarping][Library]")
{
	UAnimComposite* Composite = MakeTwoSegmentComposite();

	AddLinearCurve(Composite, CurveName, 100.0f, 100.0f);

	float Value = 0.0f;
	CHECK(UAnimationWarpingLibrary::GetCurveValueFromAnimation(Composite, CurveName, 1.5f, Value));
	CHECK(FMath::IsNearlyEqual(Value, 100.0f));
}

TEST_CASE_METHOD(FCurveValueFixture,
	"Animation::Warping::Library::GetCurveValueFromAnimation::CompositeMissingCurve",
	"[AnimationWarping][Library]")
{
	const UAnimComposite* Composite = MakeTwoSegmentComposite();

	float Value = -1.0f;
	CHECK_FALSE(UAnimationWarpingLibrary::GetCurveValueFromAnimation(Composite, TEXT("MissingCurve"), 0.25f, Value));
	CHECK(Value == 0.0f);
}

TEST_CASE_METHOD(FCurveValueFixture,
	"Animation::Warping::Library::GetCurveValueFromAnimation::CompositeSegmentWithoutCurve",
	"[AnimationWarping][Library]")
{
	UAnimComposite* Composite = MakeEmptyComposite();
	Composite->AnimationTrack.AnimSegments.Add(MakeSegment(MakeAnimationWithLinearCurve(CurveName, 0.0f, 1.0f), 0.0f));
	Composite->AnimationTrack.AnimSegments.Add(MakeSegment(MakeAnimationWithLinearCurve(TEXT("OtherCurve"), 0.0f, 1.0f), 1.0f));

	// Only the segment at the requested time is sampled, other segments are not searched for the curve.
	float Value = -1.0f;
	CHECK_FALSE(UAnimationWarpingLibrary::GetCurveValueFromAnimation(Composite, CurveName, 1.5f, Value));
	CHECK(Value == 0.0f);
}

TEST_CASE_METHOD(FCurveValueFixture,
	"Animation::Warping::Library::GetCurveValueFromAnimation::CompositeNullSegmentAnimation",
	"[AnimationWarping][Library]")
{
	UAnimComposite* Composite = MakeEmptyComposite();
	Composite->AnimationTrack.AnimSegments.Add(MakeSegment(nullptr, 0.0f));

	float Value = -1.0f;
	CHECK_FALSE(UAnimationWarpingLibrary::GetCurveValueFromAnimation(Composite, CurveName, 0.5f, Value));
	CHECK(Value == 0.0f);
}

TEST_CASE_METHOD(FCurveValueFixture,
	"Animation::Warping::Library::GetCurveValueFromAnimation::CompositeTimeOutOfRange",
	"[AnimationWarping][Library]")
{
	const UAnimComposite* Composite = MakeTwoSegmentComposite();

	float Value = -1.0f;
	CHECK_FALSE(UAnimationWarpingLibrary::GetCurveValueFromAnimation(Composite, CurveName, -0.5f, Value));
	CHECK(Value == 0.0f);

	Value = -1.0f;
	CHECK_FALSE(UAnimationWarpingLibrary::GetCurveValueFromAnimation(Composite, CurveName, 2.5f, Value));
	CHECK(Value == 0.0f);
}

TEST_CASE_METHOD(FCurveValueFixture,
	"Animation::Warping::Library::GetCurveValueFromAnimation::CompositeEmptyTrack",
	"[AnimationWarping][Library]")
{
	const UAnimComposite* Composite = MakeEmptyComposite();

	float Value = -1.0f;
	CHECK_FALSE(UAnimationWarpingLibrary::GetCurveValueFromAnimation(Composite, CurveName, 0.5f, Value));
	CHECK(Value == 0.0f);
}

TEST_CASE_METHOD(FCurveValueFixture,
	"Animation::Warping::Library::GetCurveValueFromAnimation::MontageSlotSegment",
	"[AnimationWarping][Library]")
{
	UAnimMontage* Montage = NewObject<UAnimMontage>(GetTransientPackage(), NAME_None, RF_Transient);
	Montage->SlotAnimTracks.Reset();
	AddTwoSegments(Montage->SlotAnimTracks.AddDefaulted_GetRef().AnimTrack);

	float Value = 0.0f;
	CHECK(UAnimationWarpingLibrary::GetCurveValueFromAnimation(Montage, CurveName, 1.5f, Value));
	CHECK(FMath::IsNearlyEqual(Value, 15.0f));
}

} // namespace UE::AnimationWarping::Tests
