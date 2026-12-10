// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Math/Quat.h"
#include "Math/RandomStream.h"
#include "Math/Rotator.h"
#include "Misc/AutomationTest.h"
#include "MovieSceneAnimationRotationUtils.h"

#if WITH_DEV_AUTOMATION_TESTS

/**
 * Tests for UE::MovieScene::CombineRotationAxes, the per-axis rotation combination shared by Anim Mixer
 * bone matching and the legacy skeletal animation track's match-with-bone.
 *
 * The properties checked here hold regardless of how the combination is implemented, so they catch a
 * combination that reinterprets the decomposed angles (for example as an FRotator in its native order)
 * even when individual cases look plausible.
 */
namespace UE::MovieScene::Tests::BoneMatchRotation
{

static constexpr EAutomationTestFlags TestFlags = EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter;
static constexpr int32 NumSamples = 5000;
static constexpr double RotationTolerance = 1e-6;

static FQuat MakeRandomRotation(FRandomStream& Stream)
{
	// Rejection sampling inside the unit 4-ball gives rotations uniformly distributed once normalized.
	while (true)
	{
		const FQuat Candidate(
			Stream.FRandRange(-1.0f, 1.0f), Stream.FRandRange(-1.0f, 1.0f),
			Stream.FRandRange(-1.0f, 1.0f), Stream.FRandRange(-1.0f, 1.0f));
		const double SizeSquared = Candidate.SizeSquared();
		if (SizeSquared > UE_KINDA_SMALL_NUMBER && SizeSquared <= 1.0)
		{
			return Candidate.GetNormalized();
		}
	}
}

static bool IsSameRotation(const FQuat& A, const FQuat& B)
{
	return FMath::Abs(FMath::Abs(A | B) - 1.0) <= RotationTolerance;
}

} // namespace UE::MovieScene::Tests::BoneMatchRotation

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FAnimMixerBoneMatchRotation_AllAxesMatched,
	"MovieScene.AnimMixer.BoneMatch.CombineRotationAxes.AllAxesMatched",
	UE::MovieScene::Tests::BoneMatchRotation::TestFlags)
bool FAnimMixerBoneMatchRotation_AllAxesMatched::RunTest(const FString&)
{
	using namespace UE::MovieScene;
	using namespace UE::MovieScene::Tests::BoneMatchRotation;

	FRandomStream Stream(1234);
	int32 NumFailures = 0;
	for (int32 Index = 0; Index < NumSamples; ++Index)
	{
		const FQuat Matched = MakeRandomRotation(Stream);
		const FQuat Unmatched = MakeRandomRotation(Stream);
		if (!IsSameRotation(CombineRotationAxes(Matched, Unmatched, true, true, true), Matched))
		{
			++NumFailures;
		}
	}
	return TestEqual(TEXT("Matching every axis reproduces the matched rotation"), NumFailures, 0);
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FAnimMixerBoneMatchRotation_NoAxisOrSameInput,
	"MovieScene.AnimMixer.BoneMatch.CombineRotationAxes.NoAxisOrSameInput",
	UE::MovieScene::Tests::BoneMatchRotation::TestFlags)
bool FAnimMixerBoneMatchRotation_NoAxisOrSameInput::RunTest(const FString&)
{
	using namespace UE::MovieScene;
	using namespace UE::MovieScene::Tests::BoneMatchRotation;

	FRandomStream Stream(5678);
	int32 NumNoAxisFailures = 0;
	int32 NumSameInputFailures = 0;
	for (int32 Index = 0; Index < NumSamples; ++Index)
	{
		const FQuat Matched = MakeRandomRotation(Stream);
		const FQuat Unmatched = MakeRandomRotation(Stream);
		if (!IsSameRotation(CombineRotationAxes(Matched, Unmatched, false, false, false), Unmatched))
		{
			++NumNoAxisFailures;
		}
		for (int32 AxisMask = 0; AxisMask < 8; ++AxisMask)
		{
			const bool bRoll = (AxisMask & 1) != 0;
			const bool bPitch = (AxisMask & 2) != 0;
			const bool bYaw = (AxisMask & 4) != 0;
			if (!IsSameRotation(CombineRotationAxes(Matched, Matched, bRoll, bPitch, bYaw), Matched))
			{
				++NumSameInputFailures;
			}
		}
	}
	TestEqual(TEXT("Matching no axis reproduces the unmatched rotation"), NumNoAxisFailures, 0);
	TestEqual(TEXT("Combining a rotation with itself reproduces it for every axis selection"), NumSameInputFailures, 0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FAnimMixerBoneMatchRotation_YawOnlyIsPureYaw,
	"MovieScene.AnimMixer.BoneMatch.CombineRotationAxes.YawOnlyIsPureYaw",
	UE::MovieScene::Tests::BoneMatchRotation::TestFlags)
bool FAnimMixerBoneMatchRotation_YawOnlyIsPureYaw::RunTest(const FString&)
{
	using namespace UE::MovieScene;
	using namespace UE::MovieScene::Tests::BoneMatchRotation;

	FRandomStream Stream(91011);
	int32 NumNotAboutUp = 0;
	int32 NumWrongYaw = 0;
	for (int32 Index = 0; Index < NumSamples; ++Index)
	{
		const FQuat Unmatched = MakeRandomRotation(Stream);
		const FQuat Tilt = MakeRandomRotation(Stream);
		const double TurnDegrees = Stream.FRandRange(-180.0f, 180.0f);

		// A world yaw applied to a rotation must come back as exactly that yaw when only yaw is matched.
		const FQuat Turn(FVector::UpVector, FMath::DegreesToRadians(TurnDegrees));
		const FQuat TurnedResult = CombineRotationAxes(Turn * Unmatched, Unmatched, false, false, true);
		if (!IsSameRotation(TurnedResult, Turn * Unmatched))
		{
			++NumWrongYaw;
		}

		// Whatever else differs between the two rotations, a yaw-only match only turns about up.
		const FQuat Delta = CombineRotationAxes(Tilt, Unmatched, false, false, true) * Unmatched.Inverse();
		if (FMath::Abs(Delta.X) > RotationTolerance || FMath::Abs(Delta.Y) > RotationTolerance)
		{
			++NumNotAboutUp;
		}
	}
	TestEqual(TEXT("A pure world yaw difference is matched exactly"), NumWrongYaw, 0);
	TestEqual(TEXT("A yaw-only match differs from the unmatched rotation only about up"), NumNotAboutUp, 0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FAnimMixerBoneMatchRotation_YawOnlyIgnoresBoneAxes,
	"MovieScene.AnimMixer.BoneMatch.CombineRotationAxes.YawOnlyIgnoresBoneAxes",
	UE::MovieScene::Tests::BoneMatchRotation::TestFlags)
bool FAnimMixerBoneMatchRotation_YawOnlyIgnoresBoneAxes::RunTest(const FString&)
{
	using namespace UE::MovieScene;
	using namespace UE::MovieScene::Tests::BoneMatchRotation;

	// Re-orienting a bone's local axes the same way in both poses changes neither where it points nor
	// how the two poses differ, so it must not change the yaw a yaw-only match applies. Rigs orient
	// bone axes arbitrarily, and feet in particular often sit where an Euler yaw is ill-conditioned.
	FRandomStream Stream(121314);
	int32 NumFailures = 0;
	for (int32 Index = 0; Index < NumSamples; ++Index)
	{
		const FQuat Matched = MakeRandomRotation(Stream);
		const FQuat Unmatched = MakeRandomRotation(Stream);
		const FQuat BoneAxes = MakeRandomRotation(Stream);

		const FQuat Turn = CombineRotationAxes(Matched, Unmatched, false, false, true) * Unmatched.Inverse();
		const FQuat ReorientedTurn = CombineRotationAxes(Matched * BoneAxes, Unmatched * BoneAxes, false, false, true) * (Unmatched * BoneAxes).Inverse();
		if (!IsSameRotation(Turn, ReorientedTurn))
		{
			++NumFailures;
		}
	}
	return TestEqual(TEXT("A yaw-only match does not depend on how the bone's axes are oriented"), NumFailures, 0);
}

/**
 * Left foot rotations from a transition into a walk that follows an earlier section keeping its root
 * motion, where the two component-space rotations are far apart. The foot's heading differs by 164.5
 * degrees; an Euler yaw reads 169.6 degrees here, and treating the decomposed angles as a native-order
 * FRotator lands another 180 degrees away.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FAnimMixerBoneMatchRotation_FarApartYaw,
	"MovieScene.AnimMixer.BoneMatch.CombineRotationAxes.FarApartYaw",
	UE::MovieScene::Tests::BoneMatchRotation::TestFlags)
bool FAnimMixerBoneMatchRotation_FarApartYaw::RunTest(const FString&)
{
	using namespace UE::MovieScene;

	const FQuat UnderlyingFoot = FRotator(-74.622077, 31.358058, -44.250240).Quaternion();
	const FQuat SectionFoot = FRotator(-55.058719, -88.526138, -92.397066).Quaternion();

	const FQuat Delta = CombineRotationAxes(UnderlyingFoot, SectionFoot, false, false, true) * SectionFoot.Inverse();
	const FRotator DeltaRotator = Delta.Rotator();

	TestNearlyEqual(TEXT("Yaw that aligns the foot's heading"), DeltaRotator.Yaw, 164.5052, 0.01);
	TestNearlyEqual(TEXT("No pitch introduced"), DeltaRotator.Pitch, 0.0, 0.01);
	TestNearlyEqual(TEXT("No roll introduced"), DeltaRotator.Roll, 0.0, 0.01);
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
