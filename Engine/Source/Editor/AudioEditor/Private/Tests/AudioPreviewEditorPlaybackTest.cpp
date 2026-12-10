// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "AudioDevice.h"
#include "AudioPreviewSubsystem.h"
#include "Components/AudioComponent.h"
#include "Editor.h"
#include "Sound/SoundWave.h"
#include "UObject/StrongObjectPtr.h"

BEGIN_DEFINE_SPEC(
	FAudioPreviewEditorPlaybackSpec,
	TEXT("Audio.Editor.AudioPreviewSubsystem.EditorPlayback"),
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

	UAudioPreviewSubsystem* Subsystem = nullptr;
	TArray<TStrongObjectPtr<UAudioComponent>> Components;

	// Plays the way an asset editor such as the Waveform Editor does, on a component of its own.
	bool HasAudio()
	{
		if (Subsystem && Subsystem->IsPreviewAvailable())
		{
			return true;
		}
		AddInfo(TEXT("Skipped: editor audio is unavailable"));
		return false;
	}

	UAudioComponent* PlayOnOwnComponent(bool bIsPreviewSound)
	{
		USoundWave* Wave = LoadObject<USoundWave>(nullptr, TEXT("/Engine/EngineSounds/1kSineTonePing.1kSineTonePing"));
		UAudioComponent* Component = Wave ? FAudioDevice::CreateComponent(Wave) : nullptr;
		if (!TestNotNull(TEXT("Component"), Component))
		{
			return nullptr;
		}
		Components.Emplace(Component);
		Component->bAutoDestroy = false;
		Component->bIsUISound = true;
		Component->bIsPreviewSound = bIsPreviewSound;
		Component->Play();
		return Component;
	}

END_DEFINE_SPEC(FAudioPreviewEditorPlaybackSpec)

void FAudioPreviewEditorPlaybackSpec::Define()
{
	BeforeEach([this]()
	{
		Subsystem = GEditor ? GEditor->GetEditorSubsystem<UAudioPreviewSubsystem>() : nullptr;
		if (TestNotNull(TEXT("Subsystem"), Subsystem))
		{
			// Start clean: an asset editor left playing in this session would otherwise count as previewing.
			Subsystem->StopPreview();
		}
	});

	AfterEach([this]()
	{
		for (const TStrongObjectPtr<UAudioComponent>& Component : Components)
		{
			Component->Stop();
		}
		Components.Reset();
	});

	It(TEXT("reports and stops an asset editor's preview"), [this]()
	{
		if (!HasAudio())
		{
			return;
		}

		UAudioComponent* EditorPreview = PlayOnOwnComponent(true);
		if (!EditorPreview)
		{
			return;
		}
		TestTrue(TEXT("Playing"), EditorPreview->IsPlaying());
		TestTrue(TEXT("Reported as previewing"), Subsystem->IsPreviewing());

		Subsystem->StopPreview();
		TestFalse(TEXT("Stopped"), EditorPreview->IsPlaying());
		TestFalse(TEXT("No longer previewing"), Subsystem->IsPreviewing());
	});

	It(TEXT("leaves sounds that aren't editor previews alone"), [this]()
	{
		if (!HasAudio())
		{
			return;
		}

		UAudioComponent* OtherSound = PlayOnOwnComponent(false);
		if (!OtherSound)
		{
			return;
		}
		TestFalse(TEXT("Not reported as previewing"), Subsystem->IsPreviewing());

		Subsystem->StopPreview();
		TestTrue(TEXT("Still playing"), OtherSound->IsPlaying());
	});

	It(TEXT("stops the shared voice and an asset editor's preview together"), [this]()
	{
		if (!HasAudio())
		{
			return;
		}

		Subsystem->PreviewSound(LoadObject<USoundWave>(nullptr, TEXT("/Engine/EngineSounds/1kSineTonePing.1kSineTonePing")));
		UAudioComponent* EditorPreview = PlayOnOwnComponent(true);
		if (!EditorPreview)
		{
			return;
		}
		// StopPreview resets the shared voice, so hold on to the component that was playing.
		const UAudioComponent* SharedVoice = GEditor->GetPreviewAudioComponent();
		if (!SharedVoice || !TestTrue(TEXT("Shared voice playing"), SharedVoice->IsPlaying()))
		{
			TestNotNull(TEXT("Shared voice"), SharedVoice);
			return;
		}

		Subsystem->StopPreview();
		TestFalse(TEXT("Shared voice stopped"), SharedVoice->IsPlaying());
		TestFalse(TEXT("Asset editor preview stopped"), EditorPreview->IsPlaying());
	});

	It(TEXT("doesn't report a paused asset editor preview, but stops it"), [this]()
	{
		if (!HasAudio())
		{
			return;
		}

		UAudioComponent* EditorPreview = PlayOnOwnComponent(true);
		if (!EditorPreview)
		{
			return;
		}
		EditorPreview->SetPaused(true);
		TestFalse(TEXT("Paused preview not reported"), Subsystem->IsPreviewing());

		Subsystem->StopPreview();
		TestFalse(TEXT("Paused preview stopped"), EditorPreview->IsPlaying());
	});

	It(TEXT("still reports a paused shared voice"), [this]()
	{
		if (!HasAudio())
		{
			return;
		}

		Subsystem->PreviewSound(LoadObject<USoundWave>(nullptr, TEXT("/Engine/EngineSounds/1kSineTonePing.1kSineTonePing")));
		if (!TestTrue(TEXT("Shared voice playing"), Subsystem->IsPreviewing()))
		{
			return;
		}
		Subsystem->SetPreviewPaused(true);
		TestTrue(TEXT("Paused shared voice reported"), Subsystem->IsPreviewing());

		Subsystem->StopPreview();
		TestFalse(TEXT("No longer previewing"), Subsystem->IsPreviewing());
	});

	It(TEXT("lets an asset editor replay a preview it stopped while paused"), [this]()
	{
		if (!HasAudio())
		{
			return;
		}

		UAudioComponent* EditorPreview = PlayOnOwnComponent(true);
		if (!EditorPreview)
		{
			return;
		}
		EditorPreview->SetPaused(true);
		Subsystem->StopPreview();

		EditorPreview->Play();
		TestTrue(TEXT("Replay isn't paused"), EditorPreview->GetPlayState() == EAudioComponentPlayState::Playing);
	});
}

#endif // WITH_DEV_AUTOMATION_TESTS
