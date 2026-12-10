// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Blueprint/ScriptExceptionCapture.h"
#include "Editor.h"
#include "Framework/Application/SlateApplication.h"
#include "Sound/SoundWave.h"
#include "Subsystems/AssetEditorSubsystem.h"

BEGIN_DEFINE_SPEC(
	FWaveformEditorInstantiatorSpec,
	TEXT("Audio.WaveformEditor.Instantiator"),
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

	UAssetEditorSubsystem* AssetEditors = nullptr;

	int32 NumTopLevelWindows() const
	{
		return FSlateApplication::IsInitialized() ? FSlateApplication::Get().GetInteractiveTopLevelWindows().Num() : 0;
	}

	void ExpectNoErrorWindow(USoundWave* SoundWave, int32 NumWindowsBefore)
	{
		TestFalse(TEXT("Modal window open"), FSlateApplication::IsInitialized() && FSlateApplication::Get().GetActiveModalWindow().IsValid());
		TestEqual(TEXT("Top-level windows"), NumTopLevelWindows(), NumWindowsBefore);
		TestNull(TEXT("Editor opened"), AssetEditors->FindEditorForAsset(SoundWave, false /* bFocusIfOpen */));
	}

END_DEFINE_SPEC(FWaveformEditorInstantiatorSpec)

void FWaveformEditorInstantiatorSpec::Define()
{
	BeforeEach([this]()
	{
		AssetEditors = GEditor ? GEditor->GetEditorSubsystem<UAssetEditorSubsystem>() : nullptr;
		TestNotNull(TEXT("Asset editor subsystem"), AssetEditors);
	});

	// A wave with no audio can't be opened, which is when the editor would show its error window.
	It(TEXT("raises instead of opening an error window when a script opens an empty wave"), [this]()
	{
		USoundWave* EmptyWave = NewObject<USoundWave>();
		const int32 NumWindowsBefore = NumTopLevelWindows();
		AddExpectedMessage(TEXT("found 0 total samples"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 0);

		FScopedScriptExceptionCapture Capture;
		FScopedScriptExceptionCapture::CallWithinScriptContext([this, EmptyWave]()
		{
			AssetEditors->OpenEditorForAsset(EmptyWave);
		});

		TestTrue(FString::Printf(TEXT("'%s' says why"), *Capture.GetCapturedMessage()), Capture.GetCapturedMessage().Contains(TEXT("found 0 total samples")));
		ExpectNoErrorWindow(EmptyWave, NumWindowsBefore);
	});

	It(TEXT("only logs when an automated run opens an empty wave"), [this]()
	{
		USoundWave* EmptyWave = NewObject<USoundWave>();
		const int32 NumWindowsBefore = NumTopLevelWindows();
		AddExpectedMessage(TEXT("found 0 total samples"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 1);

		AssetEditors->OpenEditorForAsset(EmptyWave);

		ExpectNoErrorWindow(EmptyWave, NumWindowsBefore);
	});
}

#endif // WITH_DEV_AUTOMATION_TESTS
