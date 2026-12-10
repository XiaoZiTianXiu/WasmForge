// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "AssetToolsModule.h"
#include "AudioPreviewSubsystem.h"
#include "Containers/Ticker.h"
#include "Editor.h"
#include "HAL/PlatformTime.h"
#include "IAssetTools.h"
#include "MetasoundEditorSubsystem.h"
#include "MetasoundGeneratorHandle.h"
#include "Misc/NamePermissionList.h"
#include "Modules/ModuleManager.h"
#include "Sound/SoundBase.h"
#include "Sound/SoundWave.h"
#include "UObject/StrongObjectPtr.h"
#include "UObject/UObjectGlobals.h"

BEGIN_DEFINE_SPEC(
	FMetaSoundEditorPreviewGeneratorHandleSpec,
	TEXT("Audio.Editor.MetaSoundEditorSubsystem.GetPreviewMetaSoundGeneratorHandle"),
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

	const FName PermissionOwner = TEXT("MetaSoundEditorPreviewGeneratorHandleSpec");
	const TCHAR* MetaSoundFolder = TEXT("/Metasound/DefaultAssets/Sources");

	UAudioPreviewSubsystem* Preview = nullptr;
	UMetaSoundEditorSubsystem* MetaSoundEditor = nullptr;

	static IAssetTools& GetAssetTools()
	{
		return FModuleManager::LoadModuleChecked<FAssetToolsModule>("AssetTools").Get();
	}

	// Loops, so it is still playing when the generator attaches and timing has a window to measure.
	static USoundBase* LoadMetaSound()
	{
		return LoadObject<USoundBase>(nullptr, TEXT("/Metasound/DefaultAssets/Sources/MSS_PlayRandom_Loop.MSS_PlayRandom_Loop"));
	}

	bool HasAudio()
	{
		if (Preview && MetaSoundEditor && Preview->IsPreviewAvailable())
		{
			return true;
		}
		AddInfo(TEXT("Skipped: editor audio is unavailable"));
		return false;
	}

	// Previews Sound and checks it started, so a None result means the getter refused rather than nothing playing.
	bool StartPreview(USoundBase* Sound)
	{
		Preview->PreviewSound(Sound);
		return TestTrue(TEXT("Previewing"), Preview->IsPreviewing());
	}

END_DEFINE_SPEC(FMetaSoundEditorPreviewGeneratorHandleSpec)

void FMetaSoundEditorPreviewGeneratorHandleSpec::Define()
{
	BeforeEach([this]()
	{
		Preview = GEditor ? GEditor->GetEditorSubsystem<UAudioPreviewSubsystem>() : nullptr;
		MetaSoundEditor = GEditor ? GEditor->GetEditorSubsystem<UMetaSoundEditorSubsystem>() : nullptr;
		TestNotNull(TEXT("Audio preview subsystem"), Preview);
		TestNotNull(TEXT("MetaSound editor subsystem"), MetaSoundEditor);
	});

	AfterEach([this]()
	{
		GetAssetTools().GetFolderPermissionList()->UnregisterOwner(PermissionOwner);
		if (Preview)
		{
			Preview->StopPreview();
		}
	});

	It(TEXT("returns None when nothing is previewing"), [this]()
	{
		if (!Preview || !MetaSoundEditor)
		{
			return;
		}
		Preview->StopPreview();
		TestNull(TEXT("Handle"), MetaSoundEditor->GetPreviewMetaSoundGeneratorHandle());
	});

	// Waits for the generator to attach and report CPU usage, without the script enabling render timing itself.
	LatentIt(TEXT("returns a handle for a previewing MetaSound that reports CPU usage"), EAsyncExecution::TaskGraphMainThread, FTimespan::FromSeconds(15.0), [this](const FDoneDelegate& Done)
	{
		USoundBase* MetaSound = LoadMetaSound();
		if (!TestNotNull(TEXT("MetaSound"), MetaSound) || !HasAudio() || !StartPreview(MetaSound))
		{
			Done.Execute();
			return;
		}

		UMetasoundGeneratorHandle* Handle = MetaSoundEditor->GetPreviewMetaSoundGeneratorHandle();
		if (!TestNotNull(TEXT("Handle"), Handle))
		{
			Done.Execute();
			return;
		}

		const double Deadline = FPlatformTime::Seconds() + 10.0;
		FTSTicker::GetCoreTicker().AddTicker(TEXT("MetaSoundEditorPreviewGeneratorHandleSpec"), 0.0f,
			[this, Done, Deadline, StrongHandle = TStrongObjectPtr<UMetasoundGeneratorHandle>(Handle)](float) -> bool
			{
				const double CPU = StrongHandle->GetCPUCoreUtilization();
				if (CPU > 0.0 || FPlatformTime::Seconds() > Deadline)
				{
					TestTrue(FString::Printf(TEXT("CPU usage %g is above zero"), CPU), CPU > 0.0);
					Done.Execute();
					return false;
				}
				return true;
			});
	});

	It(TEXT("exposes render cost to Python only"), [this]()
	{
		const UFunction* Function = UMetasoundGeneratorHandle::StaticClass()->FindFunctionByName(GET_FUNCTION_NAME_CHECKED(UMetasoundGeneratorHandle, GetRelativeRenderCost));
		if (!TestNotNull(TEXT("GetRelativeRenderCost"), Function))
		{
			return;
		}
		TestTrue(TEXT("PythonCallable"), Function->HasMetaData(TEXT("PythonCallable")));
		TestFalse(TEXT("BlueprintCallable"), Function->HasAnyFunctionFlags(FUNC_BlueprintCallable));
	});

	LatentIt(TEXT("returns a handle that reports render cost while playing and 0 once stopped"), EAsyncExecution::TaskGraphMainThread, FTimespan::FromSeconds(25.0), [this](const FDoneDelegate& Done)
	{
		USoundBase* MetaSound = LoadMetaSound();
		if (!TestNotNull(TEXT("MetaSound"), MetaSound) || !HasAudio() || !StartPreview(MetaSound))
		{
			Done.Execute();
			return;
		}

		UMetasoundGeneratorHandle* Handle = MetaSoundEditor->GetPreviewMetaSoundGeneratorHandle();
		if (!TestNotNull(TEXT("Handle"), Handle))
		{
			Done.Execute();
			return;
		}

		const double PlayingDeadline = FPlatformTime::Seconds() + 10.0;
		TSharedRef<double> StoppedDeadline = MakeShared<double>(0.0);
		FTSTicker::GetCoreTicker().AddTicker(TEXT("MetaSoundEditorPreviewGeneratorHandleSpec"), 0.0f,
			[this, Done, PlayingDeadline, StoppedDeadline, StrongHandle = TStrongObjectPtr<UMetasoundGeneratorHandle>(Handle)](float) -> bool
			{
				const float Cost = StrongHandle->GetRelativeRenderCost();
				if (*StoppedDeadline == 0.0)
				{
					if (Cost <= 0.f && FPlatformTime::Seconds() <= PlayingDeadline)
					{
						return true;
					}
					if (!TestTrue(FString::Printf(TEXT("Playing render cost %g is at least 1"), Cost), Cost >= 1.f))
					{
						Done.Execute();
						return false;
					}
					Preview->StopPreview();
					*StoppedDeadline = FPlatformTime::Seconds() + 10.0;
					return true;
				}

				if (Cost > 0.f && FPlatformTime::Seconds() <= *StoppedDeadline)
				{
					return true;
				}
				TestEqual(TEXT("Stopped render cost"), Cost, 0.f);
				Done.Execute();
				return false;
			});
	});

	It(TEXT("returns None while a sound that isn't a MetaSound previews"), [this]()
	{
		USoundWave* Wave = LoadObject<USoundWave>(nullptr, TEXT("/Engine/EngineSounds/1kSineTonePing.1kSineTonePing"));
		if (!TestNotNull(TEXT("Sound Wave"), Wave) || !HasAudio() || !StartPreview(Wave))
		{
			return;
		}
		TestNull(TEXT("Handle"), MetaSoundEditor->GetPreviewMetaSoundGeneratorHandle());
	});

	It(TEXT("returns None for a MetaSound in a folder the user can't see"), [this]()
	{
		USoundBase* MetaSound = LoadMetaSound();
		if (!TestNotNull(TEXT("MetaSound"), MetaSound) || !HasAudio() || !StartPreview(MetaSound))
		{
			return;
		}
		TestNotNull(TEXT("Handle while visible"), MetaSoundEditor->GetPreviewMetaSoundGeneratorHandle());

		GetAssetTools().GetFolderPermissionList()->AddDenyListItem(PermissionOwner, MetaSoundFolder);
		TestNull(TEXT("Handle once hidden"), MetaSoundEditor->GetPreviewMetaSoundGeneratorHandle());
	});
}

#endif // WITH_DEV_AUTOMATION_TESTS
