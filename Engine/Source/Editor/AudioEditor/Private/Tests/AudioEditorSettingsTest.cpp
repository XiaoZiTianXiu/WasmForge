// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "AudioEditorSettings.h"
#include "Engine/Engine.h"
#include "UObject/Package.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FAudioEditorSettingsPythonTest,
	TEXT("Audio.Editor.AudioEditorSettings.Python"),
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAudioEditorSettingsPythonTest::RunTest(const FString& Parameters)
{
	// A transient instance, so the test doesn't change the settings the editor is using.
	UAudioEditorSettings* Settings = NewObject<UAudioEditorSettings>(GetTransientPackage());
	const bool bWasPinned = Settings->bPinSoundCueInAssetMenu;

	// Python wraps the object as its own type (not DeveloperSettings), and reads and writes its properties.
	const FString Command = FString::Printf(
		TEXT("py s = unreal.find_object(None, '%s'); ")
		TEXT("assert isinstance(s, unreal.AudioEditorSettings); ")
		TEXT("assert isinstance(unreal.get_default_object(unreal.AudioEditorSettings), unreal.AudioEditorSettings); ")
		TEXT("s.set_editor_property('pin_sound_cue_in_asset_menu', not s.get_editor_property('pin_sound_cue_in_asset_menu'))"),
		*Settings->GetPathName());

	if (!GEngine->Exec(nullptr, *Command))
	{
		AddInfo(TEXT("Skipped: Python isn't available in this editor."));
		return true;
	}

	TestNotEqual(TEXT("Python toggled bPinSoundCueInAssetMenu"), Settings->bPinSoundCueInAssetMenu, bWasPinned);
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
