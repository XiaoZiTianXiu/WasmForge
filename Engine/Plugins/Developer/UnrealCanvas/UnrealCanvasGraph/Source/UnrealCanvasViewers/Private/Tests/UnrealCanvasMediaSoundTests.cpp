// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UnrealCanvasMediaSound.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "UnrealCanvasTestFlags.h"
#include "Misc/AutomationTest.h"
#include "Misc/ConfigCacheIni.h"

/** The mute setting is one value for every viewer, sound on until muted, and it sticks. */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUnrealCanvasMediaSoundMuteTest, "UnrealCanvas.MediaSound.Mute", UnrealCanvasTest::Flags)

bool FUnrealCanvasMediaSoundMuteTest::RunTest(const FString& Parameters)
{
	// The user's own setting (UnrealCanvasMediaSound's config key): put back exactly as found, key or no key.
	const TCHAR* Section = TEXT("UnrealCanvas.Media");
	const TCHAR* Key = TEXT("bMuted");
	bool bWas = false;
	const bool bHadKey = GConfig->GetBool(Section, Key, bWas, GEditorPerProjectIni);

	GConfig->RemoveKey(Section, Key, GEditorPerProjectIni);
	TestFalse(TEXT("sound on by default"), UnrealCanvasMediaSound::IsMuted());
	UnrealCanvasMediaSound::SetMuted(true);
	TestTrue(TEXT("muted"), UnrealCanvasMediaSound::IsMuted());
	UnrealCanvasMediaSound::SetMuted(false);
	TestFalse(TEXT("on again"), UnrealCanvasMediaSound::IsMuted());

	TestNotNull(TEXT("a speaker for muted"), UnrealCanvasMediaSound::SpeakerBrush(true));
	TestNotNull(TEXT("and for unmuted"), UnrealCanvasMediaSound::SpeakerBrush(false));
	TestTrue(TEXT("two different glyphs"), UnrealCanvasMediaSound::SpeakerBrush(true) != UnrealCanvasMediaSound::SpeakerBrush(false));

	if (bHadKey)
	{
		UnrealCanvasMediaSound::SetMuted(bWas);
	}
	else
	{
		GConfig->RemoveKey(Section, Key, GEditorPerProjectIni);
		GConfig->Flush(/*bRemoveFromCache*/ false, GEditorPerProjectIni);
	}
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
