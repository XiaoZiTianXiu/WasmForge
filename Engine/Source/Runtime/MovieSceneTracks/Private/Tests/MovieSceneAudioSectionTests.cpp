// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Math/Range.h"
#include "Misc/AutomationTest.h"
#include "Misc/FrameNumber.h"
#include "Misc/Optional.h"
#include "Misc/ScopedCVar.h"
#include "MovieScene.h"
#include "Sections/MovieSceneAudioSection.h"
#include "Sound/SoundWave.h"
#include "Tests/MovieSceneTestDataBuilders.h"
#include "Tracks/MovieSceneAudioTrack.h"
#include "UObject/Package.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace UE::MovieScene::Test
{
namespace
{

/** A one-shot sound with a known length, so the auto-size range has something to measure. */
USoundWave* MakeTwoSecondSound()
{
	USoundWave* Sound = NewObject<USoundWave>(GetTransientPackage());
	Sound->Duration = 2.0f;
	return Sound;
}

} // namespace
} // namespace UE::MovieScene::Test

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMovieSceneAudioSectionAutoSizeRangeWithoutMovieSceneTest,
		"Audio.Sequencer.MovieSceneAudioSection.AutoSizeRangeWithoutMovieScene",
		EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMovieSceneAudioSectionAutoSizeRangeWithoutMovieSceneTest::RunTest(const FString& Parameters)
{
	using namespace UE::MovieScene::Test;

	// Scripts can create a section on its own, outside any track or movie scene
	UMovieSceneAudioSection* Section = NewObject<UMovieSceneAudioSection>(GetTransientPackage());
	Section->SetSound(MakeTwoSecondSound());

	TestFalse(TEXT("A section outside a movie scene has no auto-size range"), Section->GetAutoSizeRange().IsSet());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMovieSceneAudioSectionAutoSizeRangeInMovieSceneTest,
		"Audio.Sequencer.MovieSceneAudioSection.AutoSizeRangeInMovieScene",
		EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMovieSceneAudioSectionAutoSizeRangeInMovieSceneTest::RunTest(const FString& Parameters)
{
	using namespace UE::MovieScene::Test;

	UMovieSceneTestSequence* Sequence = NewObject<UMovieSceneTestSequence>(GetTransientPackage());
	Sequence->Initialize();
	UMovieScene* MovieScene = Sequence->GetMovieScene();
	UMovieSceneAudioTrack* Track = MovieScene->AddTrack<UMovieSceneAudioTrack>();
	UMovieSceneSection* Section = Track->AddNewSound(MakeTwoSecondSound(), FFrameNumber(0));
	if (!TestNotNull(TEXT("The track added an audio section"), Section))
	{
		return false;
	}

	const TOptional<TRange<FFrameNumber>> AutoSizeRange = Section->GetAutoSizeRange();
	if (!TestTrue(TEXT("A section in a movie scene has an auto-size range"), AutoSizeRange.IsSet()))
	{
		return false;
	}

	const FFrameNumber SoundLength = MovieScene->GetTickResolution().AsFrameNumber(2.0);
	TestEqual(TEXT("The range starts at the section start"), AutoSizeRange->GetLowerBoundValue(), Section->GetInclusiveStartFrame());
	TestEqual(TEXT("The range is as long as the sound"), AutoSizeRange->GetUpperBoundValue(), Section->GetInclusiveStartFrame() + SoundLength);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMovieSceneAudioSectionIsRepeatingTest,
		"Audio.Sequencer.MovieSceneAudioSection.IsRepeating",
		EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMovieSceneAudioSectionIsRepeatingTest::RunTest(const FString& Parameters)
{
	using namespace UE::MovieScene::Test;

	UMovieSceneAudioSection* Section = NewObject<UMovieSceneAudioSection>(GetTransientPackage());
	Section->SetSound(MakeTwoSecondSound());

	// The flags disagree, so each CVar value must pick its own one
	Section->SetRepeating(true);
	Section->SetLooping(false);
	{
		FScopedCVar<bool> UseRepeating(TEXT("Sequencer.Audio.UseRepeating"), true);
		TestTrue(TEXT("With UseRepeating on, a repeating section that doesn't loop repeats"), Section->IsRepeating());
	}
	{
		FScopedCVar<bool> UseRepeating(TEXT("Sequencer.Audio.UseRepeating"), false);
		TestFalse(TEXT("With UseRepeating off, a repeating section that doesn't loop doesn't repeat"), Section->IsRepeating());
	}

	Section->SetRepeating(false);
	Section->SetLooping(true);
	{
		FScopedCVar<bool> UseRepeating(TEXT("Sequencer.Audio.UseRepeating"), true);
		TestFalse(TEXT("With UseRepeating on, a looping section that doesn't repeat doesn't repeat"), Section->IsRepeating());
	}
	{
		FScopedCVar<bool> UseRepeating(TEXT("Sequencer.Audio.UseRepeating"), false);
		TestTrue(TEXT("With UseRepeating off, a looping section that doesn't repeat repeats"), Section->IsRepeating());
	}
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
