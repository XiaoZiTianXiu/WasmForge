// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "ActiveSound.h"
#include "AudioDevice.h"
#include "AudioThread.h"
#include "AudioPreviewSubsystem.h"
#include "Blueprint/ScriptExceptionCapture.h"
#include "Components/AudioComponent.h"
#include "Editor.h"
#include "HAL/IConsoleManager.h"
#include "MetasoundBuilderSubsystem.h"
#include "MetasoundEditorSubsystem.h"
#include "MetasoundSource.h"
#include "Misc/ScopeExit.h"
#include "Subsystems/AssetEditorSubsystem.h"
#include "UObject/UObjectGlobals.h"

BEGIN_DEFINE_SPEC(
	FMetaSoundEditorPreviewInEditorSpec,
	TEXT("Audio.Editor.MetaSoundEditor.PreviewInEditor"),
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

	UAudioPreviewSubsystem* Preview = nullptr;
	UMetaSoundEditorSubsystem* Subsystem = nullptr;
	UMetaSoundSource* MetaSound = nullptr;

	static UAssetEditorSubsystem* GetAssetEditors()
	{
		return GEditor ? GEditor->GetEditorSubsystem<UAssetEditorSubsystem>() : nullptr;
	}

	bool HasAudio()
	{
		if (Preview && Preview->IsPreviewAvailable())
		{
			return true;
		}
		AddInfo(TEXT("Skipped: editor audio is unavailable"));
		return false;
	}

	// RaiseScriptError only reports from inside a script frame, which a direct C++ call doesn't have.
	FString CaptureErrors(TFunction<void()>&& Call)
	{
		FScopedScriptExceptionCapture Capture;
		FScopedScriptExceptionCapture::CallWithinScriptContext(MoveTemp(Call));
		return Capture.GetCapturedMessage();
	}

	void ExpectRaise(const FString& Expected, TFunction<void()>&& Call)
	{
		AddExpectedMessagePlain(Expected, ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 1);
		const FString Raised = CaptureErrors(MoveTemp(Call));
		TestTrue(FString::Printf(TEXT("Raised the expected script error (got '%s')"), *Raised), Raised.Contains(Expected));
	}

	// Reads audio-thread state, so only call it where audio has no thread of its own, as in the editor.
	const FActiveSound* FindPreviewActiveSound()
	{
		UAudioComponent* PreviewComponent = GEditor ? GEditor->GetPreviewAudioComponent() : nullptr;
		FAudioDevice* AudioDevice = PreviewComponent ? PreviewComponent->GetAudioDevice() : nullptr;
		if (!AudioDevice)
		{
			return nullptr;
		}
		for (const FActiveSound* ActiveSound : AudioDevice->GetActiveSounds())
		{
			if (ActiveSound->GetAudioComponentID() == PreviewComponent->GetAudioComponentID())
			{
				return ActiveSound;
			}
		}
		return nullptr;
	}

END_DEFINE_SPEC(FMetaSoundEditorPreviewInEditorSpec)

void FMetaSoundEditorPreviewInEditorSpec::Define()
{
	BeforeEach([this]()
	{
		Preview = GEditor ? GEditor->GetEditorSubsystem<UAudioPreviewSubsystem>() : nullptr;
		Subsystem = GEditor ? GEditor->GetEditorSubsystem<UMetaSoundEditorSubsystem>() : nullptr;
		TestNotNull(TEXT("MetaSound editor subsystem"), Subsystem);

		// Loops, so the preview is still playing when the checks run.
		MetaSound = LoadObject<UMetaSoundSource>(nullptr, TEXT("/Metasound/DefaultAssets/Sources/MSS_PlayRandom_Loop.MSS_PlayRandom_Loop"));
		TestNotNull(TEXT("MetaSound"), MetaSound);
	});

	AfterEach([this]()
	{
		if (Preview)
		{
			Preview->StopPreview();
		}
		UAssetEditorSubsystem* AssetEditors = GetAssetEditors();
		if (MetaSound && AssetEditors)
		{
			AssetEditors->CloseAllEditorsForAsset(MetaSound);
		}
	});

	// StartTime only reaches graphs that implement the Start Time interface, as this one does.
	It(TEXT("plays through the open editor from the start time"), [this]()
	{
		UMetaSoundSource* StartTimeMetaSound = LoadObject<UMetaSoundSource>(nullptr, TEXT("/Game/Tests/Audio/MetaSound/MSS_StartTime_Passthrough.MSS_StartTime_Passthrough"));
		if (!TestNotNull(TEXT("Start Time MetaSound"), StartTimeMetaSound) || !HasAudio())
		{
			return;
		}
		GetAssetEditors()->OpenEditorForAsset(StartTimeMetaSound);
		ON_SCOPE_EXIT
		{
			GetAssetEditors()->CloseAllEditorsForAsset(StartTimeMetaSound);
		};

		const FString Raised = CaptureErrors([this, StartTimeMetaSound]() { Subsystem->PreviewMetaSoundInEditor(StartTimeMetaSound, 1.5); });
		TestEqual(TEXT("Raised error"), Raised, FString());

		const UAudioComponent* PreviewComponent = GEditor->GetPreviewAudioComponent();
		TestTrue(TEXT("Previewing the MetaSound"), PreviewComponent && PreviewComponent->Sound == StartTimeMetaSound);
		if (IsAudioThreadRunning())
		{
			AddInfo(TEXT("Start time not checked: audio has its own thread"));
			return;
		}
		const FActiveSound* ActiveSound = FindPreviewActiveSound();
		if (TestNotNull(TEXT("Active sound"), ActiveSound))
		{
			TestEqual(TEXT("Start time"), ActiveSound->RequestedStartTime, 1.5f);
		}
	});

	It(TEXT("plays a MetaSound without the Start Time interface from the start"), [this]()
	{
		if (!MetaSound || !HasAudio())
		{
			return;
		}
		GetAssetEditors()->OpenEditorForAsset(MetaSound);

		const FString Raised = CaptureErrors([this]() { Subsystem->PreviewMetaSoundInEditor(MetaSound); });
		TestEqual(TEXT("Raised error"), Raised, FString());
		const UAudioComponent* PreviewComponent = GEditor->GetPreviewAudioComponent();
		TestTrue(TEXT("Previewing the MetaSound"), PreviewComponent && PreviewComponent->IsPlaying() && PreviewComponent->Sound == MetaSound);
	});

	It(TEXT("rejects a start time for a MetaSound without the Start Time interface"), [this]()
	{
		if (!MetaSound)
		{
			return;
		}
		GetAssetEditors()->OpenEditorForAsset(MetaSound);
		ExpectRaise(TEXT("doesn't implement the Start Time interface"), [this]() { Subsystem->PreviewMetaSoundInEditor(MetaSound, 1.5); });
	});

	// Live audition is what makes graph edits audible during the preview; only the editor's play path sets it up.
	It(TEXT("auditions live when the editor has live audition on"), [this]()
	{
		if (!MetaSound || !HasAudio())
		{
			return;
		}
		IConsoleVariable* LiveAudition = IConsoleManager::Get().FindConsoleVariable(TEXT("au.MetaSound.Editor.Experimental.EnableLiveAudition"));
		if (!TestNotNull(TEXT("Live audition setting"), LiveAudition))
		{
			return;
		}
		const bool bWasEnabled = LiveAudition->GetBool();
		LiveAudition->Set(true);
		ON_SCOPE_EXIT
		{
			LiveAudition->Set(bWasEnabled);
		};
		GetAssetEditors()->OpenEditorForAsset(MetaSound);

		const FString Raised = CaptureErrors([this]() { Subsystem->PreviewMetaSoundInEditor(MetaSound); });
		TestEqual(TEXT("Raised error"), Raised, FString());
		EMetaSoundBuilderResult Result = EMetaSoundBuilderResult::Failed;
		const UMetaSoundSourceBuilder* Builder = Cast<UMetaSoundSourceBuilder>(Subsystem->FindOrBeginBuilding(MetaSound, Result));
		if (TestNotNull(TEXT("Builder"), Builder))
		{
			TestTrue(TEXT("Live updates"), Builder->GetLiveUpdatesEnabled());
		}
	});

	It(TEXT("rejects a MetaSound with no open editor"), [this]()
	{
		if (!MetaSound)
		{
			return;
		}
		ExpectRaise(TEXT("has no open MetaSound editor"), [this]() { Subsystem->PreviewMetaSoundInEditor(MetaSound); });
	});

	It(TEXT("rejects a negative start time or a null MetaSound"), [this]()
	{
		if (!MetaSound)
		{
			return;
		}
		ExpectRaise(TEXT("StartTime must be zero or more"), [this]() { Subsystem->PreviewMetaSoundInEditor(MetaSound, -1.0); });
		ExpectRaise(TEXT("MetaSound must not be None"), [this]() { Subsystem->PreviewMetaSoundInEditor(nullptr); });
	});
}

#endif // WITH_DEV_AUTOMATION_TESTS
