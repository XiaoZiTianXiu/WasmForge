// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Blueprint/ScriptExceptionCapture.h"
#include "Containers/UnrealString.h"
#include "Delegates/IDelegateInstance.h"
#include "Misc/AutomationTest.h"
#include "Misc/FrameRate.h"
#include "Misc/FrameNumber.h"
#include "Misc/Guid.h"
#include "MovieScene.h"
#include "Sections/MovieSceneAudioSection.h"
#include "Sound/SoundAttenuation.h"
#include "Sound/SoundBase.h"
#include "Sound/SoundCue.h"
#include "Sound/SoundNodeRandom.h"
#include "Sound/SoundWave.h"
#include "Templates/Casts.h"
#include "Templates/Function.h"
#include "Tests/MovieSceneTestDataBuilders.h"
#include "Tracks/MovieSceneAudioTrack.h"
#include "UObject/Package.h"
#include "UObject/UObjectGlobals.h"

// FCoreUObjectDelegates::OnObjectModified only exists in the editor.
#if WITH_EDITOR && WITH_DEV_AUTOMATION_TESTS

namespace UE::MovieScene::Test
{
namespace
{

/**
 * An audio section in a real sequence that counts how often it is passed to Modify(). Modify() is what records a
 * change for undo and dirties the package, and MarkAsChanged() is what changes the signature that invalidates
 * compiled evaluation data, so a script setter has to do both.
 */
struct FAudioSectionSetterFixture
{
	FAudioSectionSetterFixture()
	{
		UMovieSceneTestSequence* Sequence = NewObject<UMovieSceneTestSequence>(GetTransientPackage());
		Sequence->Initialize();
		UMovieSceneAudioTrack* Track = Sequence->GetMovieScene()->AddTrack<UMovieSceneAudioTrack>();
		Section = CastChecked<UMovieSceneAudioSection>(Track->AddNewSound(NewObject<USoundWave>(GetTransientPackage()), FFrameNumber(0)));

		ModifiedHandle = FCoreUObjectDelegates::OnObjectModified.AddLambda([this](UObject* Object)
		{
			if (Object == Section)
			{
				++NumModified;
			}
		});
	}

	~FAudioSectionSetterFixture()
	{
		FCoreUObjectDelegates::OnObjectModified.Remove(ModifiedHandle);
	}

	/** Runs Setter and checks it modified the section and changed its signature, or did neither if bExpectChange is false. */
	void ExpectSetter(FAutomationTestBase& Test, const FString& What, bool bExpectChange, TFunctionRef<void()> Setter)
	{
		// OnObjectModified fires once per object per frame, and the editor only clears that between frames
		FCoreUObjectDelegates::ObjectsModifiedThisFrame.Remove(Section);
		NumModified = 0;
		const FGuid SignatureBefore = Section->GetSignature();

		Setter();

		if (bExpectChange)
		{
			Test.TestEqual(FString::Printf(TEXT("%s modifies the section once"), *What), NumModified, 1);
			Test.TestNotEqual(FString::Printf(TEXT("%s changes the section signature"), *What), Section->GetSignature(), SignatureBefore);
		}
		else
		{
			Test.TestEqual(FString::Printf(TEXT("%s with the current value doesn't modify the section"), *What), NumModified, 0);
			Test.TestEqual(FString::Printf(TEXT("%s with the current value keeps the signature"), *What), Section->GetSignature(), SignatureBefore);
		}
	}

	UMovieSceneAudioSection* Section = nullptr;
	int32 NumModified = 0;
	FDelegateHandle ModifiedHandle;
};

/** Calls Setter as a script would and returns the script error it raised, or an empty string. */
FString CaptureScriptError(TFunctionRef<void()> Setter)
{
	FScopedScriptExceptionCapture Capture;
	FScopedScriptExceptionCapture::CallWithinScriptContext([&Setter]() { Setter(); });
	return Capture.GetCapturedMessage();
}

/** An audio section in a real sequence playing a one-shot sound of the given length. */
UMovieSceneAudioSection* MakeSectionWithSound(USoundBase* Sound)
{
	UMovieSceneTestSequence* Sequence = NewObject<UMovieSceneTestSequence>(GetTransientPackage());
	Sequence->Initialize();
	UMovieSceneAudioTrack* Track = Sequence->GetMovieScene()->AddTrack<UMovieSceneAudioTrack>();
	return CastChecked<UMovieSceneAudioSection>(Track->AddNewSound(Sound, FFrameNumber(0)));
}

USoundWave* MakeSoundWave(float Duration, bool bLooping)
{
	USoundWave* Sound = NewObject<USoundWave>(GetTransientPackage());
	Sound->Duration = Duration;
	Sound->bLooping = bLooping;
	return Sound;
}

} // namespace
} // namespace UE::MovieScene::Test

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMovieSceneAudioSectionSettersRecordChangesTest,
		"Audio.Sequencer.MovieSceneAudioSection.SettersRecordChanges",
		EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMovieSceneAudioSectionSettersRecordChangesTest::RunTest(const FString& Parameters)
{
	using namespace UE::MovieScene::Test;

	FAudioSectionSetterFixture Fixture;
	UMovieSceneAudioSection* Section = Fixture.Section;

	USoundWave* OtherSound = NewObject<USoundWave>(GetTransientPackage());
	Fixture.ExpectSetter(*this, TEXT("SetSound"), true, [Section, OtherSound]() { Section->SetSound(OtherSound); });

	const FFrameNumber NewStartOffset = Section->GetStartOffset() + 100;
	Fixture.ExpectSetter(*this, TEXT("SetStartOffset"), true, [Section, NewStartOffset]() { Section->SetStartOffset(NewStartOffset); });
	Fixture.ExpectSetter(*this, TEXT("SetStartOffset"), false, [Section, NewStartOffset]() { Section->SetStartOffset(NewStartOffset); });

	const bool bNewLooping = !Section->GetLooping();
	Fixture.ExpectSetter(*this, TEXT("SetLooping"), true, [Section, bNewLooping]() { Section->SetLooping(bNewLooping); });
	Fixture.ExpectSetter(*this, TEXT("SetLooping"), false, [Section, bNewLooping]() { Section->SetLooping(bNewLooping); });

	// There is no getter for the raw repeating flag; a new section starts with it off
	Fixture.ExpectSetter(*this, TEXT("SetRepeating"), true, [Section]() { Section->SetRepeating(true); });
	Fixture.ExpectSetter(*this, TEXT("SetRepeating"), false, [Section]() { Section->SetRepeating(true); });

	const bool bNewSuppressSubtitles = !Section->GetSuppressSubtitles();
	Fixture.ExpectSetter(*this, TEXT("SetSuppressSubtitles"), true, [Section, bNewSuppressSubtitles]() { Section->SetSuppressSubtitles(bNewSuppressSubtitles); });
	Fixture.ExpectSetter(*this, TEXT("SetSuppressSubtitles"), false, [Section, bNewSuppressSubtitles]() { Section->SetSuppressSubtitles(bNewSuppressSubtitles); });

	const bool bNewOverrideAttenuation = !Section->GetOverrideAttenuation();
	Fixture.ExpectSetter(*this, TEXT("SetOverrideAttenuation"), true, [Section, bNewOverrideAttenuation]() { Section->SetOverrideAttenuation(bNewOverrideAttenuation); });
	Fixture.ExpectSetter(*this, TEXT("SetOverrideAttenuation"), false, [Section, bNewOverrideAttenuation]() { Section->SetOverrideAttenuation(bNewOverrideAttenuation); });

	USoundAttenuation* Attenuation = NewObject<USoundAttenuation>(GetTransientPackage());
	Fixture.ExpectSetter(*this, TEXT("SetAttenuationSettings"), true, [Section, Attenuation]() { Section->SetAttenuationSettings(Attenuation); });
	Fixture.ExpectSetter(*this, TEXT("SetAttenuationSettings"), false, [Section, Attenuation]() { Section->SetAttenuationSettings(Attenuation); });

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMovieSceneAudioSectionScriptStartOffsetTest,
		"Audio.Sequencer.MovieSceneAudioSection.ScriptStartOffset",
		EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMovieSceneAudioSectionScriptStartOffsetTest::RunTest(const FString& Parameters)
{
	using namespace UE::MovieScene::Test;

	UMovieSceneAudioSection* Section = MakeSectionWithSound(MakeSoundWave(2.0f, false));
	const FFrameNumber SoundEnd = Section->GetTypedOuter<UMovieScene>()->GetTickResolution().AsFrameNumber(2.0);

	FString Raised = CaptureScriptError([Section]() { Section->K2_SetStartOffset(FFrameNumber(-1)); });
	TestTrue(FString::Printf(TEXT("A negative offset raises '%s'"), *Raised), Raised.Contains(TEXT("SetStartOffset")) && Raised.Contains(TEXT("must be 0 or more")));
	TestEqual(TEXT("A negative offset is not applied"), Section->GetStartOffset(), FFrameNumber(0));

	Raised = CaptureScriptError([Section, SoundEnd]() { Section->K2_SetStartOffset(SoundEnd); });
	TestTrue(FString::Printf(TEXT("An offset at the sound's end raises '%s'"), *Raised), Raised.Contains(TEXT("must be less than")));
	TestEqual(TEXT("An offset at the sound's end is not applied"), Section->GetStartOffset(), FFrameNumber(0));

	const FFrameNumber LastFrame(SoundEnd.Value - 1);
	Raised = CaptureScriptError([Section, LastFrame]() { Section->K2_SetStartOffset(LastFrame); });
	TestEqual(TEXT("An offset inside the sound raises nothing"), Raised, FString());
	TestEqual(TEXT("An offset inside the sound is applied"), Section->GetStartOffset(), LastFrame);

	// A repeating section wraps the offset, so any non-negative one is valid. Which flag counts depends on
	// Sequencer.Audio.UseRepeating, so set both.
	Section->SetLooping(true);
	Section->SetRepeating(true);
	const FFrameNumber PastEnd(SoundEnd.Value * 3);
	Raised = CaptureScriptError([Section, PastEnd]() { Section->K2_SetStartOffset(PastEnd); });
	TestEqual(TEXT("A repeating section accepts an offset past the sound's end"), Raised, FString());
	TestEqual(TEXT("The repeating section's offset is applied"), Section->GetStartOffset(), PastEnd);

	UMovieSceneAudioSection* NoLengthSection = MakeSectionWithSound(MakeSoundWave(0.0f, false));
	Raised = CaptureScriptError([NoLengthSection]() { NoLengthSection->K2_SetStartOffset(FFrameNumber(10)); });
	TestEqual(TEXT("A sound that reports no length raises nothing"), Raised, FString());
	TestEqual(TEXT("A sound that reports no length takes the offset"), NoLengthSection->GetStartOffset(), FFrameNumber(10));

	// Tools set the offset through the C++ setter, which stays unchecked
	Section->SetStartOffset(FFrameNumber(-5));
	TestEqual(TEXT("The C++ setter applies any offset"), Section->GetStartOffset(), FFrameNumber(-5));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMovieSceneAudioSectionScriptPlayUntilFinishedTest,
		"Audio.Sequencer.MovieSceneAudioSection.ScriptPlayUntilFinished",
		EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMovieSceneAudioSectionScriptPlayUntilFinishedTest::RunTest(const FString& Parameters)
{
	using namespace UE::MovieScene::Test;

	UMovieSceneAudioSection* LoopingSection = MakeSectionWithSound(MakeSoundWave(2.0f, true));
	FString Raised = CaptureScriptError([LoopingSection]() { LoopingSection->K2_SetPlayUntilFinished(true); });
	TestTrue(FString::Printf(TEXT("A looping sound raises '%s'"), *Raised), Raised.Contains(TEXT("SetPlayUntilFinished")) && Raised.Contains(TEXT("looping sound")));
	TestFalse(TEXT("A looping sound's section isn't set to play until finished"), LoopingSection->GetPlayUntilFinished());

	USoundCue* RandomCue = NewObject<USoundCue>(GetTransientPackage());
	RandomCue->FirstNode = NewObject<USoundNodeRandom>(RandomCue);
	UMovieSceneAudioSection* RandomSection = MakeSectionWithSound(RandomCue);
	Raised = CaptureScriptError([RandomSection]() { RandomSection->K2_SetPlayUntilFinished(true); });
	TestTrue(FString::Printf(TEXT("A cue with a Random node raises '%s'"), *Raised), Raised.Contains(TEXT("Random or Branch")));
	TestFalse(TEXT("A Random cue's section isn't set to play until finished"), RandomSection->GetPlayUntilFinished());

	UMovieSceneAudioSection* OneShotSection = MakeSectionWithSound(MakeSoundWave(2.0f, false));
	Raised = CaptureScriptError([OneShotSection]() { OneShotSection->K2_SetPlayUntilFinished(true); });
	TestEqual(TEXT("A one-shot sound raises nothing"), Raised, FString());
	TestTrue(TEXT("A one-shot sound's section plays until finished"), OneShotSection->GetPlayUntilFinished());

	UMovieSceneAudioSection* NoSoundSection = MakeSectionWithSound(MakeSoundWave(2.0f, false));
	NoSoundSection->SetSound(nullptr);
	Raised = CaptureScriptError([NoSoundSection]() { NoSoundSection->K2_SetPlayUntilFinished(true); });
	TestEqual(TEXT("A section with no sound raises nothing"), Raised, FString());
	TestTrue(TEXT("A section with no sound is set to play until finished"), NoSoundSection->GetPlayUntilFinished());

	// Turning it off never raises
	Raised = CaptureScriptError([LoopingSection]() { LoopingSection->K2_SetPlayUntilFinished(false); });
	TestEqual(TEXT("Turning it off on a looping sound raises nothing"), Raised, FString());
	return true;
}

#endif // WITH_EDITOR && WITH_DEV_AUTOMATION_TESTS
