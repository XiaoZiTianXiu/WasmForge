// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Tests/MovieScenePropertyTypeSafetyTests.h"
#include "Tests/MovieSceneTestDataBuilders.h"

#include "Channels/MovieSceneDoubleChannel.h"
#include "Channels/MovieSceneFloatChannel.h"
#include "Channels/MovieSceneIntegerChannel.h"
#include "Channels/MovieSceneStringChannel.h"
#include "Compilation/MovieSceneCompiledDataManager.h"
#include "EntitySystem/MovieSceneEntitySystemLinker.h"
#include "EntitySystem/MovieSceneEntitySystemRunner.h"
#include "Evaluation/MovieSceneEvaluationTemplateInstance.h"
#include "IMovieScenePlayer.h"
#include "Misc/AutomationTest.h"
#include "MovieScene.h"
#include "MovieSceneSequence.h"
#include "Sections/MovieSceneDoubleSection.h"
#include "Sections/MovieSceneFloatSection.h"
#include "Sections/MovieSceneIntegerSection.h"
#include "Sections/MovieSceneStringSection.h"
#include "Tracks/MovieSceneDoubleTrack.h"
#include "Tracks/MovieSceneFloatTrack.h"
#include "Tracks/MovieSceneIntegerTrack.h"
#include "Tracks/MovieSceneStringTrack.h"
#include "UObject/Package.h"
#include "UObject/StrongObjectPtr.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(MovieScenePropertyTypeSafetyTests)

#if WITH_DEV_AUTOMATION_TESTS

namespace UE::MovieScene::Test
{

// Minimal player that evaluates a sequence against a caller-supplied linker.
// AUTORTFM_ENABLE because IMovieScenePlayer is AutoRTFM-enabled.
struct AUTORTFM_ENABLE FPropertyTypeSafetyTestPlayer : IMovieScenePlayer
{
	FMovieSceneRootEvaluationTemplateInstance Template;
	UMovieSceneEntitySystemLinker* TestLinker = nullptr;

	virtual FMovieSceneRootEvaluationTemplateInstance& GetEvaluationTemplate() override { return Template; }
	virtual UMovieSceneEntitySystemLinker* ConstructEntitySystemLinker() override { return TestLinker; }
	UE_DEPRECATED_OVERRIDE(5.4, "Camera cut management has moved to UMovieSceneCameraCutTrackInstance")
	virtual void UpdateCameraCut(UObject* CameraObject, const EMovieSceneCameraCutParams& CameraCutParams) override {}
	UE_DEPRECATED_OVERRIDE(5.5, "Viewport settings management has moved to FViewportSettingsPlaybackCapability")
	virtual void SetViewportSettings(const TMap<FViewportClient*, EMovieSceneViewportParams>& ViewportParamsMap) override {}
	UE_DEPRECATED_OVERRIDE(5.5, "Viewport settings management has moved to FViewportSettingsPlaybackCapability")
	virtual void GetViewportSettings(TMap<FViewportClient*, EMovieSceneViewportParams>& ViewportParamsMap) const override {}
	virtual EMovieScenePlayerStatus::Type GetPlaybackStatus() const override { return EMovieScenePlayerStatus::Playing; }
	virtual void SetPlaybackStatus(EMovieScenePlayerStatus::Type InPlaybackStatus) override {}
};

// Compile and evaluate the supplied root sequence at each of the given frames in turn, driving the full runtime
// property pipeline (including UMovieScenePropertyInstantiatorSystem and pre-animated state capture).
static void EvaluateSequenceAtFrames(UMovieSceneSequence& RootSequence, TConstArrayView<FFrameNumber> Frames)
{
	UMovieSceneCompiledDataManager* CompiledDataManager = UMovieSceneCompiledDataManager::GetPrecompiledData();
	TStrongObjectPtr<UMovieSceneEntitySystemLinker> Linker(NewObject<UMovieSceneEntitySystemLinker>(GetTransientPackage()));
	TSharedPtr<FMovieSceneEntitySystemRunner> Runner = Linker->GetRunner();

	TGuardValue<FEntityManager*> DebugVizGuard(GEntityManagerForDebuggingVisualizers, &Linker->EntityManager);

	FPropertyTypeSafetyTestPlayer Player;
	Player.TestLinker = Linker.Get();

	CompiledDataManager->Compile(&RootSequence);
	Player.Template.Initialize(RootSequence, Player, CompiledDataManager);

	const FFrameRate TickResolution = RootSequence.GetMovieScene()->GetTickResolution();
	for (FFrameNumber Frame : Frames)
	{
		Runner->QueueUpdate(
			FMovieSceneContext(FMovieSceneEvaluationRange(FFrameTime(Frame), TickResolution), EMovieScenePlayerStatus::Playing),
			Player.Template.GetRootInstanceHandle());
		Runner->Flush();
	}

	Player.Template.TearDown();
}

static void EvaluateSequenceAtFrame0(UMovieSceneSequence& RootSequence)
{
	EvaluateSequenceAtFrames(RootSequence, { FFrameNumber(0) });
}

} // namespace UE::MovieScene::Test


IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMovieScenePropertyTypeMismatchRejectedTest,
		"System.Engine.Sequencer.PropertyTypeSafety.MismatchedTrackIsRejected",
		EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMovieScenePropertyTypeMismatchRejectedTest::RunTest(const FString& Parameters)
{
	using namespace UE::MovieScene::Test;

	TStrongObjectPtr<UMovieScenePropertyTypeSafetyTestObject> TestObject(NewObject<UMovieScenePropertyTypeSafetyTestObject>());

	// A sentinel the (incompatible) string track must never be allowed to overwrite.
	const int32 Sentinel = 0x7FABCDEF;
	TestObject->IntProperty = Sentinel;

	TStrongObjectPtr<UMovieSceneSequence> RootSequence(FSequenceBuilder()
		.AddObjectBinding(TestObject.Get())
		.AddPropertyTrack<UMovieSceneStringTrack>(GET_MEMBER_NAME_CHECKED(UMovieScenePropertyTypeSafetyTestObject, IntProperty))
			.AddSection(0, 5000)
				.AddKey<FMovieSceneStringChannel, FString>(0, 0, TEXT("not an int"))
			.Pop()
		.Pop()
	.Sequence.Get());

	EvaluateSequenceAtFrame0(*RootSequence);

	TestEqual(TEXT("Incompatible string track must not modify the int property"), TestObject->IntProperty, Sentinel);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMovieScenePropertyTypeMismatchInSharedGroupRejectedTest,
		"System.Engine.Sequencer.PropertyTypeSafety.MismatchedTrackInSharedGroupIsRejected",
		EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMovieScenePropertyTypeMismatchInSharedGroupRejectedTest::RunTest(const FString& Parameters)
{
	using namespace UE::MovieScene::Test;

	TStrongObjectPtr<UMovieScenePropertyTypeSafetyTestObject> TestObject(NewObject<UMovieScenePropertyTypeSafetyTestObject>());

	// Both tracks bind the same object and property path, so they share one property group. The compatible
	// integer track must apply, and the string track must be rejected whichever of them resolves the group first.
	const int32 Expected = 42;

	TStrongObjectPtr<UMovieSceneSequence> RootSequence(FSequenceBuilder()
		.AddObjectBinding(TestObject.Get())
		.AddPropertyTrack<UMovieSceneIntegerTrack>(GET_MEMBER_NAME_CHECKED(UMovieScenePropertyTypeSafetyTestObject, IntProperty))
			.AddSection(0, 5000)
				.AddKey<FMovieSceneIntegerChannel, int32>(0, 0, Expected)
			.Pop()
		.Pop()
		.AddPropertyTrack<UMovieSceneStringTrack>(GET_MEMBER_NAME_CHECKED(UMovieScenePropertyTypeSafetyTestObject, IntProperty))
			.AddSection(0, 5000)
				.AddKey<FMovieSceneStringChannel, FString>(0, 0, TEXT("not an int"))
			.Pop()
		.Pop()
	.Sequence.Get());

	EvaluateSequenceAtFrame0(*RootSequence);

	TestEqual(TEXT("Incompatible string track sharing a group must not modify the int property"), TestObject->IntProperty, Expected);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMovieScenePropertyFloatAndDoubleSharedGroupTest,
		"System.Engine.Sequencer.PropertyTypeSafety.FloatAndDoubleTracksShareDoubleProperty",
		EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMovieScenePropertyFloatAndDoubleSharedGroupTest::RunTest(const FString& Parameters)
{
	using namespace UE::MovieScene::Test;

	TStrongObjectPtr<UMovieScenePropertyTypeSafetyTestObject> TestObject(NewObject<UMovieScenePropertyTypeSafetyTestObject>());

	// A float track and a double track bound to the same double property share one property group. The double
	// section starts first, so the double track resolves the group alone. The float track then joins that group and
	// must be converted to double precision, so it still drives the double property correctly once the double
	// section has ended and it is the only contributor left.
	TStrongObjectPtr<UMovieSceneSequence> RootSequence(FSequenceBuilder()
		.AddObjectBinding(TestObject.Get())
		.AddPropertyTrack<UMovieSceneDoubleTrack>(GET_MEMBER_NAME_CHECKED(UMovieScenePropertyTypeSafetyTestObject, DoubleProperty))
			.AddSection(0, 2500)
				.AddKey<FMovieSceneDoubleChannel, double>(0, 0, 20.0)
			.Pop()
		.Pop()
		.AddPropertyTrack<UMovieSceneFloatTrack>(GET_MEMBER_NAME_CHECKED(UMovieScenePropertyTypeSafetyTestObject, DoubleProperty))
			.AddSection(1000, 5000)
				.AddKey<FMovieSceneFloatChannel, float>(0, 1000, 10.f)
			.Pop()
		.Pop()
	.Sequence.Get());

	EvaluateSequenceAtFrames(*RootSequence, { FFrameNumber(0), FFrameNumber(1500), FFrameNumber(3000) });

	TestEqual(TEXT("Float track that joined a double property group must drive the double property"), TestObject->DoubleProperty, 10.0);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMovieScenePropertyTypeMatchAppliedTest,
		"System.Engine.Sequencer.PropertyTypeSafety.MatchedTrackIsApplied",
		EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMovieScenePropertyTypeMatchAppliedTest::RunTest(const FString& Parameters)
{
	using namespace UE::MovieScene::Test;

	TStrongObjectPtr<UMovieScenePropertyTypeSafetyTestObject> TestObject(NewObject<UMovieScenePropertyTypeSafetyTestObject>());
	TestObject->StringProperty = TEXT("initial");

	const FString Expected = TEXT("animated");

	TStrongObjectPtr<UMovieSceneSequence> RootSequence(FSequenceBuilder()
		.AddObjectBinding(TestObject.Get())
		.AddPropertyTrack<UMovieSceneStringTrack>(GET_MEMBER_NAME_CHECKED(UMovieScenePropertyTypeSafetyTestObject, StringProperty))
			.AddSection(0, 5000)
				.AddKey<FMovieSceneStringChannel, FString>(0, 0, Expected)
			.Pop()
		.Pop()
	.Sequence.Get());

	EvaluateSequenceAtFrame0(*RootSequence);

	TestEqual(TEXT("Compatible string track must animate the string property"), TestObject->StringProperty, Expected);

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
