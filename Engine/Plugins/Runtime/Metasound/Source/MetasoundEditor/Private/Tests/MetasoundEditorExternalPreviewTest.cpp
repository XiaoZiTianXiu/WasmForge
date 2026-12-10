// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "AudioPreviewSubsystem.h"
#include "Editor.h"
#include "MetasoundAssetBase.h"
#include "MetasoundEditor.h"
#include "MetasoundEditorGraph.h"
#include "MetasoundEditorGraphBuilder.h"
#include "MetasoundUObjectRegistry.h"
#include "Sound/SoundBase.h"
#include "Sound/SoundWave.h"
#include "Subsystems/AssetEditorSubsystem.h"
#include "UObject/UObjectGlobals.h"

BEGIN_DEFINE_SPEC(
	FMetaSoundEditorExternalPreviewSpec,
	TEXT("Audio.Editor.MetaSoundEditor.ExternalPreview"),
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

	UAudioPreviewSubsystem* Preview = nullptr;
	USoundBase* MetaSound = nullptr;

	static UAssetEditorSubsystem* GetAssetEditors()
	{
		return GEditor ? GEditor->GetEditorSubsystem<UAssetEditorSubsystem>() : nullptr;
	}

	static UMetasoundEditorGraph* GetGraph(USoundBase& InMetaSound)
	{
		FMetasoundAssetBase* Asset = Metasound::IMetasoundUObjectRegistry::Get().GetObjectAsAssetBase(&InMetaSound);
		return Asset ? Cast<UMetasoundEditorGraph>(Asset->GetGraph()) : nullptr;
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

END_DEFINE_SPEC(FMetaSoundEditorExternalPreviewSpec)

void FMetaSoundEditorExternalPreviewSpec::Define()
{
	BeforeEach([this]()
	{
		Preview = GEditor ? GEditor->GetEditorSubsystem<UAudioPreviewSubsystem>() : nullptr;
		TestNotNull(TEXT("Audio preview subsystem"), Preview);

		// Loops, so the preview is still playing when the checks run.
		MetaSound = LoadObject<USoundBase>(nullptr, TEXT("/Metasound/DefaultAssets/Sources/MSS_PlayRandom_Loop.MSS_PlayRandom_Loop"));
		UAssetEditorSubsystem* AssetEditors = GetAssetEditors();
		if (TestNotNull(TEXT("MetaSound"), MetaSound) && TestNotNull(TEXT("Asset editor subsystem"), AssetEditors))
		{
			AssetEditors->OpenEditorForAsset(MetaSound);
		}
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

	It(TEXT("treats a scripted preview of its MetaSound as its own"), [this]()
	{
		if (!MetaSound || !HasAudio())
		{
			return;
		}
		UMetasoundEditorGraph* Graph = GetGraph(*MetaSound);
		if (!TestNotNull(TEXT("Graph"), Graph))
		{
			return;
		}

		Preview->PreviewSound(MetaSound);
		TestTrue(TEXT("Previewing"), Preview->IsPreviewing());
		TestTrue(TEXT("The open editor follows the preview"), Graph->IsPreviewing());
	});

	It(TEXT("treats a Content Browser preview of its MetaSound as its own"), [this]()
	{
		if (!MetaSound || !HasAudio() || !GEditor)
		{
			return;
		}
		UMetasoundEditorGraph* Graph = GetGraph(*MetaSound);
		if (!TestNotNull(TEXT("Graph"), Graph))
		{
			return;
		}

		// The Content Browser's play button goes through PlayPreviewSound.
		GEditor->PlayPreviewSound(MetaSound);
		TestTrue(TEXT("The open editor follows the preview"), Graph->IsPreviewing());
	});

	// Every preview gets a new component, so a restart has to move the editor onto it.
	It(TEXT("follows a restarted preview of its MetaSound"), [this]()
	{
		if (!MetaSound || !HasAudio())
		{
			return;
		}
		UMetasoundEditorGraph* Graph = GetGraph(*MetaSound);
		if (!TestNotNull(TEXT("Graph"), Graph))
		{
			return;
		}

		Preview->PreviewSound(MetaSound);
		Preview->PreviewSound(MetaSound);
		TestTrue(TEXT("The open editor follows the new preview"), Graph->IsPreviewing());
	});

	// A second timer would advance the play time twice per frame.
	It(TEXT("keeps one playback timer when Play is pressed again"), [this]()
	{
		using namespace Metasound::Editor;

		if (!MetaSound || !HasAudio())
		{
			return;
		}
		TSharedPtr<FEditor> Editor = FGraphBuilder::GetEditorForMetasound(*MetaSound);
		if (!TestValid(TEXT("Editor"), Editor))
		{
			return;
		}

		Editor->Play();
		const TSharedPtr<FActiveTimerHandle> Timer = Editor->GetPlaybackTimerForTesting();
		if (!TestValid(TEXT("Timer after the first Play"), Timer))
		{
			return;
		}
		Editor->Play();
		TestTrue(TEXT("Same timer after the second Play"), Editor->GetPlaybackTimerForTesting() == Timer);
	});

	It(TEXT("keeps one playback timer when a scripted preview restarts it"), [this]()
	{
		using namespace Metasound::Editor;

		if (!MetaSound || !HasAudio())
		{
			return;
		}
		TSharedPtr<FEditor> Editor = FGraphBuilder::GetEditorForMetasound(*MetaSound);
		if (!TestValid(TEXT("Editor"), Editor))
		{
			return;
		}

		Editor->Play();
		const TSharedPtr<FActiveTimerHandle> Timer = Editor->GetPlaybackTimerForTesting();
		if (!TestValid(TEXT("Timer after Play"), Timer))
		{
			return;
		}
		Preview->PreviewSound(MetaSound);
		TestTrue(TEXT("Same timer after the scripted preview"), Editor->GetPlaybackTimerForTesting() == Timer);
	});

	It(TEXT("ignores a preview of another sound"), [this]()
	{
		if (!MetaSound || !HasAudio())
		{
			return;
		}
		UMetasoundEditorGraph* Graph = GetGraph(*MetaSound);
		USoundWave* Wave = LoadObject<USoundWave>(nullptr, TEXT("/Engine/EngineSounds/1kSineTonePing.1kSineTonePing"));
		if (!TestNotNull(TEXT("Graph"), Graph) || !TestNotNull(TEXT("Sound Wave"), Wave))
		{
			return;
		}

		Preview->PreviewSound(Wave);
		TestTrue(TEXT("Previewing"), Preview->IsPreviewing());
		TestFalse(TEXT("The open editor stays idle"), Graph->IsPreviewing());
	});
}

#endif // WITH_DEV_AUTOMATION_TESTS
