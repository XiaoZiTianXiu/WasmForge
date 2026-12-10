// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Tests/AnimMixerSequenceParityFixture.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "AnimGenOfflineGeneratorSection.h"
#include "AnimGenOfflineGeneratorTrack.h"
#include "Misc/ScopeExit.h"

namespace UE::AnimGenOffline::Tests
{

using namespace UE::MovieScene::Tests;

/**
 * Writes a private UPROPERTY by name, so a test can drive a section the plugin only fills in itself.
 *
 * ReflectedPropertyType and the element size are both checked, so a property that keeps its name but changes
 * type is rejected instead of being written through a mismatched pointer.
 */
template<typename PropertyType, typename ReflectedPropertyType>
static bool SetPrivateProperty(UObject* Object, const TCHAR* PropertyName, const PropertyType& Value)
{
	FProperty* Property = Object ? Object->GetClass()->FindPropertyByName(FName(PropertyName)) : nullptr;
	ReflectedPropertyType* TypedProperty = CastField<ReflectedPropertyType>(Property);
	if (TypedProperty == nullptr || TypedProperty->ArrayDim != 1 || TypedProperty->GetElementSize() != sizeof(PropertyType))
	{
		return false;
	}

	*TypedProperty->template ContainerPtrToValuePtr<PropertyType>(Object) = Value;
	return true;
}

/** * Puts a generated animation on the mixer track, playing an animation built for the test.
 *
 * Added as a child of the mixer track, so the section resolves to the same animation target as the
 * rest of the mixer rather than forming a mixer of its own.
 */
static UAnimGenOfflineGeneratorSection* AddGeneratedAnimationLayer(
	FMixerSequenceFixture& Fixture,
	UAnimSequence* Sequence,
	int32 RowIndex)
{
	UAnimGenOfflineGeneratorTrack* Track = Cast<UAnimGenOfflineGeneratorTrack>(
		Fixture.MixerTrack->AddChildTrack(
			Fixture.Binding, UAnimGenOfflineGeneratorTrack::StaticClass(), RowIndex));
	if (!Track)
	{
		Fixture.FailureReason = TEXT("The generated animation track could not be added to the mixer track.");
		return nullptr;
	}

	UAnimGenOfflineGeneratorSection* Section =
		Cast<UAnimGenOfflineGeneratorSection>(Track->AddNewSectionOnRow(FFrameNumber(0), RowIndex));
	if (!Section)
	{
		Fixture.FailureReason = TEXT("The generated animation section could not be created.");
		return nullptr;
	}

	Section->SetRange(TRange<FFrameNumber>(FFrameNumber(0), FFrameNumber(Fixture.TickResolution * 3)));

	// A generated section normally fills these in itself, from a generation it ran, and keeps them private
	// with no way to supply one, so the property system stands in and a rename or retype fails here.
	if (!SetPrivateProperty<TObjectPtr<UAnimSequence>, FObjectProperty>(Section, TEXT("AnimSequence"), Sequence))
	{
		Fixture.FailureReason = TEXT("The generated section has no object AnimSequence property to fill in.");
		return nullptr;
	}

	// The section publishes its own target alongside the one the mixer track's decoration adds, so
	// the two have to agree or which mixer this contributes to depends on component write order.
	if (!SetPrivateProperty<TInstancedStruct<FMovieSceneMixedAnimationTarget>, FStructProperty>(
		Section, TEXT("MixedAnimationTarget"), Fixture.MixerTrack->MixedAnimationTarget))
	{
		Fixture.FailureReason = TEXT("The generated section has no struct MixedAnimationTarget property to set.");
		return nullptr;
	}

	// Evaluating in place is read off the pose generator a generated section normally owns, which is
	// abstract and keeps the flag private. That path places the root through an operation of its own,
	// covered directly by the SetRootBone op test.

	return Section;
}

} // namespace UE::AnimGenOffline::Tests

// 1. Layer generated animation over a distinct base animation and bake the legacy and mixer evaluation paths.
// 2. Compare their outputs and verify that generated motion reaches the result instead of both paths returning only the base.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FAnimGenOfflineMixerParity_GeneratedAnimation,
	"Animation.AnimGenOffline.Core.AnimMixer.SequenceParity.GeneratedAnimation",
	UE::MovieScene::Tests::GSequenceParityTestFlags)
bool FAnimGenOfflineMixerParity_GeneratedAnimation::RunTest(const FString&)
{
	using namespace UE::MovieScene;
	using namespace UE::MovieScene::Tests;
	using namespace UE::AnimGenOffline::Tests;

	FScopedAnimOpCVar RestoreCVar;

	FMixerSequenceFixture Fixture;
	// The fixture has no destructor, so without this a failure path leaves a running player and a live
	// evaluation template registered with the entity system.
	ON_SCOPE_EXIT
	{
		Fixture.Teardown();
	};
	if (!Fixture.Setup())
	{
		AddError(Fixture.FailureReason);
		return false;
	}

	constexpr int32 NumSamples = 5;

	// Layered over an animation section, because a generated section on its own would be compared
	// against nothing and a mixer that dropped it entirely would still agree with itself.
	if (Fixture.AddAnimationLayer(MakeTestAnimSequence(Fixture.GetSkeleton(), 2.0f, 0), 0, 1.0f) == nullptr)
	{
		AddError(TEXT("The base animation layer could not be added."));
		return false;
	}

	if (AddGeneratedAnimationLayer(Fixture, MakeTestAnimSequence(Fixture.GetSkeleton(), 2.0f, 1), 1) == nullptr)
	{
		AddError(Fixture.FailureReason);
		return false;
	}

	if (!Fixture.StartPlayer())
	{
		AddError(Fixture.FailureReason);
		return false;
	}

	const TArray<AnimMixerBakeEvaluation::FBakeResult> TaskRun = Fixture.Bake(false, NumSamples);
	const TArray<AnimMixerBakeEvaluation::FBakeResult> NodeRun = Fixture.Bake(true, NumSamples);

	// A generated section that never reached the mixer would leave both backends baking the base
	// animation, which agrees with itself and proves nothing about the conversion.
	{
		FMixerSequenceFixture BaseOnly;
		ON_SCOPE_EXIT
		{
			BaseOnly.Teardown();
		};
		if (!BaseOnly.Setup()
			|| BaseOnly.AddAnimationLayer(MakeTestAnimSequence(BaseOnly.GetSkeleton(), 2.0f, 0), 0, 1.0f) == nullptr
			|| !BaseOnly.StartPlayer())
		{
			AddError(TEXT("The generated animation comparison fixture could not be built."));
			return false;
		}

		const TArray<AnimMixerBakeEvaluation::FBakeResult> BaseRun = BaseOnly.Bake(false, NumSamples);

		TestTrue(TEXT("The generated animation reached the mixer's output"),
			MeasureLargestDelta(BaseRun, TaskRun) > GPositionTolerance);
	}

	CompareBakedRuns(*this, TaskRun, NodeRun, TEXT("GeneratedAnimation"));

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
