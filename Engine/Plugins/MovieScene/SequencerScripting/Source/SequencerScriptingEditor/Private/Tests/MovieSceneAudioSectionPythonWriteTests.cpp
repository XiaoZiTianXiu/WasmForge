// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "CoreTypes.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Containers/UnrealString.h"
#include "IPythonScriptPlugin.h"
#include "LevelSequence.h"
#include "Misc/AutomationTest.h"
#include "Misc/FrameNumber.h"
#include "Misc/ScopedCVar.h"
#include "MovieScene.h"
#include "PythonScriptTypes.h"
#include "Sections/MovieSceneAudioSection.h"
#include "Sound/SoundAttenuation.h"
#include "Sound/SoundWave.h"
#include "Tracks/MovieSceneAudioTrack.h"
#include "UObject/Package.h"
#include "UObject/StrongObjectPtr.h"

namespace MovieSceneAudioSectionPythonWriteTests
{
	/** Runs Script in Python and reports its output as test errors if it raises. */
	bool RunPython(FAutomationTestBase& Test, const FString& Script)
	{
		FPythonCommandEx Command;
		Command.ExecutionMode = EPythonCommandExecutionMode::ExecuteFile;
		Command.Command = Script;
		const bool bSucceeded = IPythonScriptPlugin::Get()->ExecPythonCommandEx(Command);
		if (!bSucceeded)
		{
			for (const FPythonLogOutputEntry& Entry : Command.LogOutput)
			{
				Test.AddError(Entry.Output);
			}
		}
		return bSucceeded;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMovieSceneAudioSectionPythonWritesTest,
		"Audio.Sequencer.MovieSceneAudioSection.PythonWrites",
		EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMovieSceneAudioSectionPythonWritesTest::RunTest(const FString& Parameters)
{
	using namespace MovieSceneAudioSectionPythonWriteTests;

	if (!IPythonScriptPlugin::Get()->IsPythonAvailable())
	{
		AddWarning(TEXT("Python is unavailable, so the audio section Python write test was skipped"));
		return true;
	}

	// The direct-write path for attributes and set_editor_property changes with this CVar, so both settings are covered
	for (const bool bEnforceEditorPropertyAccess : { false, true })
	{
		FScopedCVar<bool> EnforceEditorPropertyAccess(TEXT("Editor.Scripting.EnforceEditorPropertyAccess"), bEnforceEditorPropertyAccess);
		// IsRepeating() reads the repeating flag only while this is on, and there is no other getter for it
		FScopedCVar<bool> UseRepeating(TEXT("Sequencer.Audio.UseRepeating"), true);
		const FString Context = bEnforceEditorPropertyAccess ? TEXT("with editor property access enforced") : TEXT("with editor property access not enforced");

		TStrongObjectPtr<ULevelSequence> Sequence(NewObject<ULevelSequence>(GetTransientPackage()));
		Sequence->Initialize();
		UMovieSceneAudioTrack* Track = Sequence->GetMovieScene()->AddTrack<UMovieSceneAudioTrack>();
		UMovieSceneAudioSection* Section = CastChecked<UMovieSceneAudioSection>(Track->CreateNewSection());
		Track->AddSection(*Section);

		// A new section starts with looping on for legacy content, so the looping writes below set the opposite of its starting value
		const bool bInitialLooping = Section->GetLooping();

		TStrongObjectPtr<USoundWave> Sound(NewObject<USoundWave>(GetTransientPackage()));
		Sound->Duration = 2.0f;
		TStrongObjectPtr<USoundAttenuation> Attenuation(NewObject<USoundAttenuation>(GetTransientPackage()));

		const FString Lookup = FString::Printf(
			TEXT("import unreal\n")
			TEXT("section = unreal.find_object(None, '%s')\n")
			TEXT("sound = unreal.find_object(None, '%s')\n")
			TEXT("attenuation = unreal.find_object(None, '%s')\n")
			TEXT("looping = %s\n"),
			*Section->GetPathName(), *Sound->GetPathName(), *Attenuation->GetPathName(), bInitialLooping ? TEXT("False") : TEXT("True"));

		const bool bRefusedRan = RunPython(*this, Lookup + TEXT(
			"writes = {'sound': sound, 'start_frame_offset': unreal.FrameNumber(5), 'looping': looping, 'repeating': True,\n"
			"          'play_until_finished': True, 'suppress_subtitles': True,\n"
			"          'override_attenuation': True, 'attenuation_settings': attenuation}\n"
			"for name, value in writes.items():\n"
			"    assert not hasattr(section, name), name + ' is still a Python attribute'\n"
			"    for write in (lambda: setattr(section, name, value), lambda: section.set_editor_property(name, value)):\n"
			"        try:\n"
			"            write()\n"
			"        except Exception:\n"
			"            continue\n"
			"        raise AssertionError(name + ' was written from Python')\n"));
		TestTrue(FString::Printf(TEXT("Python refuses attribute and set_editor_property writes %s"), *Context), bRefusedRan);

		TestNull(FString::Printf(TEXT("The sound is unchanged %s"), *Context), Section->GetSound());
		TestEqual(FString::Printf(TEXT("The start offset is unchanged %s"), *Context), Section->GetStartOffset(), FFrameNumber(0));
		TestEqual(FString::Printf(TEXT("Looping is unchanged %s"), *Context), Section->GetLooping(), bInitialLooping);
		TestFalse(FString::Printf(TEXT("Repeating is unchanged %s"), *Context), Section->IsRepeating());
		TestFalse(FString::Printf(TEXT("Play until finished is unchanged %s"), *Context), Section->GetPlayUntilFinished());
		TestFalse(FString::Printf(TEXT("Subtitle suppression is unchanged %s"), *Context), Section->GetSuppressSubtitles());
		TestFalse(FString::Printf(TEXT("The attenuation override is unchanged %s"), *Context), Section->GetOverrideAttenuation());
		TestNull(FString::Printf(TEXT("The attenuation settings are unchanged %s"), *Context), Section->GetAttenuationSettings());

		const bool bSettersRan = RunPython(*this, Lookup + TEXT(
			"section.set_sound(sound)\n"
			"section.set_start_offset(unreal.FrameNumber(5))\n"
			"section.set_looping(looping)\n"
			"section.set_repeating(True)\n"
			"section.set_play_until_finished(True)\n"
			"section.set_suppress_subtitles(True)\n"
			"section.set_override_attenuation(True)\n"
			"section.set_attenuation_settings(attenuation)\n"));
		TestTrue(FString::Printf(TEXT("Python's set_* methods run %s"), *Context), bSettersRan);

		TestEqual(FString::Printf(TEXT("set_sound applies %s"), *Context), Section->GetSound(), static_cast<USoundBase*>(Sound.Get()));
		TestEqual(FString::Printf(TEXT("set_start_offset applies %s"), *Context), Section->GetStartOffset(), FFrameNumber(5));
		TestEqual(FString::Printf(TEXT("set_looping applies %s"), *Context), Section->GetLooping(), !bInitialLooping);
		TestTrue(FString::Printf(TEXT("set_repeating applies %s"), *Context), Section->IsRepeating());
		TestTrue(FString::Printf(TEXT("set_play_until_finished applies %s"), *Context), Section->GetPlayUntilFinished());
		TestTrue(FString::Printf(TEXT("set_suppress_subtitles applies %s"), *Context), Section->GetSuppressSubtitles());
		TestTrue(FString::Printf(TEXT("set_override_attenuation applies %s"), *Context), Section->GetOverrideAttenuation());
		TestEqual(FString::Printf(TEXT("set_attenuation_settings applies %s"), *Context), Section->GetAttenuationSettings(), Attenuation.Get());
	}

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
