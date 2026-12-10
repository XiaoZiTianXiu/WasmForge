// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Engine/Engine.h"
#include "MetasoundEditorSettings.h"
#include "UObject/Package.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FMetasoundEditorSettingsPythonTest,
	TEXT("Audio.Metasound.MetasoundEditorSettings.Python"),
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FMetasoundEditorSettingsPythonTest::RunTest(const FString& Parameters)
{
	// A transient instance, so the test doesn't change the settings the editor is using. DefaultAuthor has no edit side
	// effects, unlike the audition properties, which update the MetaSound target page whichever instance is edited.
	UMetasoundEditorSettings* Settings = NewObject<UMetasoundEditorSettings>(GetTransientPackage());
	Settings->DefaultAuthor = TEXT("Author");

	// Python wraps the object as its own type (not Object), and reads and writes its properties.
	const FString Command = FString::Printf(
		TEXT("py s = unreal.find_object(None, '%s'); ")
		TEXT("assert isinstance(s, unreal.MetasoundEditorSettings); ")
		TEXT("assert isinstance(unreal.get_default_object(unreal.MetasoundEditorSettings), unreal.MetasoundEditorSettings); ")
		TEXT("s.set_editor_property('default_author', s.get_editor_property('default_author') + 'FromPython')"),
		*Settings->GetPathName());

	if (!GEngine->Exec(nullptr, *Command))
	{
		AddInfo(TEXT("Skipped: Python isn't available in this editor."));
		return true;
	}

	TestEqual(TEXT("Python appended to DefaultAuthor"), Settings->DefaultAuthor, FString(TEXT("AuthorFromPython")));
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
