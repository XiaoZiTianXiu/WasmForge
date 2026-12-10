// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "AssetImportTask.h"
#include "AssetToolsModule.h"
#include "Audio.h"
#include "Components/AudioComponent.h"
#include "Containers/Ticker.h"
#include "Editor.h"
#include "EditorReimportHandler.h"
#include "Factories/SoundFactory.h"
#include "HAL/PlatformTime.h"
#include "HAL/FileManager.h"
#include "HAL/IConsoleManager.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/FileHelper.h"
#include "Misc/Guid.h"
#include "Misc/OutputDeviceRedirector.h"
#include "Misc/Paths.h"
#include "ObjectTools.h"
#include "Sound/SoundWave.h"
#include "UObject/StrongObjectPtr.h"

namespace SoundFactoryImportFailureSpecPrivate
{
	class FLogLineCounter : public FOutputDevice
	{
	public:
		explicit FLogLineCounter(const TCHAR* InText)
			: Text(InText)
		{
			GLog->AddOutputDevice(this);
		}

		virtual ~FLogLineCounter() override
		{
			GLog->RemoveOutputDevice(this);
		}

		int32 GetCount()
		{
			GLog->Flush();
			return Count;
		}

		virtual void Serialize(const TCHAR* Message, ELogVerbosity::Type Verbosity, const FName& Category) override
		{
			if (FCString::Strstr(Message, Text))
			{
				++Count;
			}
		}

	private:
		const TCHAR* Text;
		int32 Count = 0;
	};

	// Unattended, a message dialog never shows; it only leaves a line in the log.
	class FMessageDialogCounter : public FLogLineCounter
	{
	public:
		FMessageDialogCounter()
			: FLogLineCounter(TEXT("Message dialog closed"))
		{
		}
	};

	class FScopedConsoleVariable
	{
	public:
		FScopedConsoleVariable(const TCHAR* Name, const TCHAR* Value)
			: Variable(IConsoleManager::Get().FindConsoleVariable(Name))
		{
			if (Variable)
			{
				OldValue = Variable->GetString();
				Priority = static_cast<EConsoleVariableFlags>(Variable->GetFlags() & ECVF_SetByMask);
				Variable->Set(Value, Priority);
			}
		}

		~FScopedConsoleVariable()
		{
			if (Variable)
			{
				Variable->Set(*OldValue, Priority);
			}
		}

		bool IsValid() const
		{
			return Variable != nullptr;
		}

	private:
		IConsoleVariable* Variable = nullptr;
		FString OldValue;
		EConsoleVariableFlags Priority = ECVF_SetByCode;
	};
}

BEGIN_DEFINE_SPEC(
	FSoundFactoryImportFailureSpec,
	TEXT("Audio.Editor.SoundFactory.ImportFailure"),
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

	static constexpr int32 WaveSampleRate = 48000;
	static constexpr int32 NumFrames = 4800;

	TArray<TWeakObjectPtr<USoundWave>> CreatedWaves;
	TArray<FString> TempFiles;

	FString WriteWaveFile(const TArray<uint8>& FileData)
	{
		const FString File = FPaths::ConvertRelativePathToFull(
			FPaths::CreateTempFilename(*FPaths::AutomationTransientDir(), TEXT("SoundFactoryImportFailureSpec"), TEXT(".wav")));
		TestTrue(TEXT("Write wave file"), FFileHelper::SaveArrayToFile(FileData, *File));
		TempFiles.Add(File);
		return File;
	}

	static TArray<uint8> MakeWave(int32 NumChannels = 1)
	{
		TArray<int16> Samples;
		Samples.SetNumZeroed(NumFrames * NumChannels);
		TArray<uint8> FileData;
		SerializeWaveFile(FileData, reinterpret_cast<const uint8*>(Samples.GetData()), Samples.Num() * Samples.GetTypeSize(),
			NumChannels, WaveSampleRate);
		return FileData;
	}

	static TArray<uint8> MakeWaveWithNoChannels()
	{
		TArray<uint8> FileData = MakeWave();
		constexpr int32 ChannelCountOffset = 22;
		const uint16 NoChannels = 0;
		FMemory::Memcpy(FileData.GetData() + ChannelCountOffset, &NoChannels, sizeof(NoChannels));
		return FileData;
	}

	static TArray<uint8> MakeWaveWithNoSampleRate()
	{
		TArray<uint8> FileData = MakeWave();
		constexpr int32 SampleRateOffset = 24;
		const uint32 NoSampleRate = 0;
		FMemory::Memcpy(FileData.GetData() + SampleRateOffset, &NoSampleRate, sizeof(NoSampleRate));
		return FileData;
	}

	// Appends a 'smpl' chunk whose one loop ends before it starts.
	static TArray<uint8> MakeWaveWithBackwardsLoop()
	{
		TArray<uint8> FileData = MakeWave();
		constexpr uint32 SampleChunkId = uint32('s') | (uint32('m') << 8) | (uint32('p') << 16) | (uint32('l') << 24);
		const uint32 Chunk[] =
		{
			SampleChunkId, 36 + 24,
			0, 0, 0, 60, 0, 0, 0, 1, 0,
			1, 0, 100, 50, 0, 0
		};
		FileData.Append(reinterpret_cast<const uint8*>(Chunk), sizeof(Chunk));
		const uint32 RiffSize = FileData.Num() - 8;
		FMemory::Memcpy(FileData.GetData() + 4, &RiffSize, sizeof(RiffSize));
		return FileData;
	}

	USoundWave* ImportAutomated(const FString& File, UFactory* Factory = nullptr, const FString& OverwriteName = FString())
	{
		UAssetImportTask* Task = NewObject<UAssetImportTask>();
		Task->Factory = Factory;
		Task->Filename = File;
		Task->DestinationPath = TEXT("/Game/SoundFactoryImportFailureSpec");
		Task->DestinationName = OverwriteName.IsEmpty()
			? FString::Printf(TEXT("SW_Spec_%s"), *FGuid::NewGuid().ToString(EGuidFormats::Short))
			: OverwriteName;
		Task->bReplaceExisting = !OverwriteName.IsEmpty();
		Task->bAutomated = true;
		Task->bSave = false;
		FModuleManager::LoadModuleChecked<FAssetToolsModule>("AssetTools").Get().ImportAssetTasks({ Task });

		USoundWave* Wave = Task->GetObjects().IsEmpty() ? nullptr : Cast<USoundWave>(Task->GetObjects()[0]);
		CreatedWaves.Add(Wave);
		return Wave;
	}

	void ExpectFailureWithoutDialog(const FString& File, const TCHAR* ExpectedError, UFactory* Factory = nullptr)
	{
		AddExpectedError(ExpectedError, EAutomationExpectedErrorFlags::Contains, 1);
		AddExpectedError(TEXT("Failed to import sound wave"), EAutomationExpectedErrorFlags::Contains, 1);
		SoundFactoryImportFailureSpecPrivate::FMessageDialogCounter Dialogs;
		TestNull(TEXT("Imported wave"), ImportAutomated(File, Factory));
		TestEqual(TEXT("Message dialogs"), Dialogs.GetCount(), 0);
	}

	// Owned here, since the component has no owner to keep it alive while the test waits.
	TStrongObjectPtr<UAudioComponent> PlayingComponent;

	bool SkipWithoutAudio(const FDoneDelegate& Done)
	{
		if (GEngine->UseSound())
		{
			return false;
		}
		AddInfo(TEXT("No audio, so nothing plays for the import to stop; skipping."));
		Done.Execute();
		return true;
	}

	// Plays Wave, then imports File over it once the audio device has picked the sound up, so the import has components to stop.
	void ImportOverPlayingWave(USoundWave* Wave, const FString& File, const FDoneDelegate& Done, TFunction<void()>&& Check)
	{
		// The test wave is a tenth of a second, so it has to loop to still be playing when the import runs.
		Wave->bLooping = true;
		UWorld* World = GEditor ? GEditor->GetEditorWorldContext().World() : nullptr;
		UAudioComponent* Component = World
			? UGameplayStatics::CreateSound2D(World, Wave, 1.0f, 1.0f, 0.0f, nullptr,
				false /* bPersistAcrossLevelTransition */, false /* bAutoDestroy */)
			: nullptr;
		if (!Component)
		{
			AddError(TEXT("Couldn't create an audio component to play the wave"));
			Done.Execute();
			return;
		}
		Component->bIsUISound = true;
		Component->Play();
		PlayingComponent.Reset(Component);

		const double StartTime = FPlatformTime::Seconds();
		const TWeakObjectPtr<USoundWave> WeakWave = Wave;
		FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([this, WeakWave, File, Done, Check = MoveTemp(Check), StartTime](float)
		{
			if (FPlatformTime::Seconds() - StartTime < 0.5)
			{
				return true;
			}
			if (!WeakWave.IsValid())
			{
				AddError(TEXT("The wave was deleted before the import ran"));
				Done.Execute();
				return false;
			}
			SoundFactoryImportFailureSpecPrivate::FLogLineCounter Stops(TEXT("Stopping the following AudioComponents"));
			ImportAutomated(File, nullptr, WeakWave->GetName());
			TestEqual(TEXT("Import stopped the playing component"), Stops.GetCount(), 1);
			Check();
			Done.Execute();
			return false;
		}));
	}

END_DEFINE_SPEC(FSoundFactoryImportFailureSpec)

void FSoundFactoryImportFailureSpec::Define()
{
	AfterEach([this]()
	{
		if (UAudioComponent* Component = PlayingComponent.Get())
		{
			Component->Stop();
			Component->DestroyComponent();
		}
		PlayingComponent.Reset();

		TArray<UObject*> ToDelete;
		for (const TWeakObjectPtr<USoundWave>& Wave : CreatedWaves)
		{
			if (Wave.IsValid())
			{
				ToDelete.Add(Wave.Get());
			}
		}
		ObjectTools::ForceDeleteObjects(ToDelete, false /* bShowConfirmation */);
		CreatedWaves.Reset();

		for (const FString& File : TempFiles)
		{
			IFileManager::Get().Delete(*File);
		}
		TempFiles.Reset();
	});

	Describe(TEXT("A refused import over a playing sound"), [this]()
	{
		LatentIt(TEXT("restarts the components it stopped"), [this](const FDoneDelegate& Done)
		{
			if (SkipWithoutAudio(Done))
			{
				return;
			}
			USoundWave* Wave = ImportAutomated(WriteWaveFile(MakeWave()));
			if (!TestNotNull(TEXT("Imported wave"), Wave))
			{
				Done.Execute();
				return;
			}
			// Held by the check, as the import runs on a later tick.
			using SoundFactoryImportFailureSpecPrivate::FScopedConsoleVariable;
			TSharedRef<FScopedConsoleVariable> LengthLimit =
				MakeShared<FScopedConsoleVariable>(TEXT("au.SoundWaveImportLengthLimitInSeconds"), TEXT("0.01"));
			if (!TestTrue(TEXT("Length limit cvar"), LengthLimit->IsValid()))
			{
				Done.Execute();
				return;
			}
			AddExpectedError(TEXT("over the limit of"), EAutomationExpectedErrorFlags::Contains, 1);
			AddExpectedError(TEXT("Failed to import sound wave"), EAutomationExpectedErrorFlags::Contains, 1);
			ImportOverPlayingWave(Wave, WriteWaveFile(MakeWave()), Done, [this, LengthLimit]()
			{
				TestTrue(TEXT("Component playing again"), PlayingComponent.IsValid() && PlayingComponent->IsPlaying());
			});
		});

		LatentIt(TEXT("leaves the sound as it was for a sample loop that ends before it starts"), [this](const FDoneDelegate& Done)
		{
			if (SkipWithoutAudio(Done))
			{
				return;
			}
			USoundWave* Wave = ImportAutomated(WriteWaveFile(MakeWave()));
			if (!TestNotNull(TEXT("Imported wave"), Wave))
			{
				Done.Execute();
				return;
			}
			const float Duration = Wave->Duration;
			AddExpectedError(TEXT("EndFrame must be greater than StartFrame"), EAutomationExpectedErrorFlags::Contains, 1);
			AddExpectedError(TEXT("Found sample loops with invalid start and end frames"), EAutomationExpectedErrorFlags::Contains, 1);
			AddExpectedError(TEXT("Failed to import sound wave"), EAutomationExpectedErrorFlags::Contains, 1);
			ImportOverPlayingWave(Wave, WriteWaveFile(MakeWaveWithBackwardsLoop()), Done, [this, Wave, Duration]()
			{
				TestEqual(TEXT("Duration"), Wave->Duration, Duration);
				TestTrue(TEXT("Component playing again"), PlayingComponent.IsValid() && PlayingComponent->IsPlaying());
			});
		});

		LatentIt(TEXT("leaves the sound as it was for an unsupported channel count"), [this](const FDoneDelegate& Done)
		{
			if (SkipWithoutAudio(Done))
			{
				return;
			}
			USoundWave* Wave = ImportAutomated(WriteWaveFile(MakeWave()));
			if (!TestNotNull(TEXT("Imported wave"), Wave))
			{
				Done.Execute();
				return;
			}
			const float Duration = Wave->Duration;
			AddExpectedError(TEXT("has unsupported number of channels 3"), EAutomationExpectedErrorFlags::Contains, 1);
			AddExpectedError(TEXT("Failed to import sound wave"), EAutomationExpectedErrorFlags::Contains, 1);
			ImportOverPlayingWave(Wave, WriteWaveFile(MakeWave(3)), Done, [this, Wave, Duration]()
			{
				TestEqual(TEXT("Duration"), Wave->Duration, Duration);
				TestEqual(TEXT("Channels"), Wave->NumChannels, 1);
				TestTrue(TEXT("Component playing again"), PlayingComponent.IsValid() && PlayingComponent->IsPlaying());
			});
		});

		LatentIt(TEXT("plays the new audio after a successful import"), [this](const FDoneDelegate& Done)
		{
			if (SkipWithoutAudio(Done))
			{
				return;
			}
			USoundWave* Wave = ImportAutomated(WriteWaveFile(MakeWave()));
			if (!TestNotNull(TEXT("Imported wave"), Wave))
			{
				Done.Execute();
				return;
			}
			ImportOverPlayingWave(Wave, WriteWaveFile(MakeWave()), Done, [this]()
			{
				TestTrue(TEXT("Component playing again"), PlayingComponent.IsValid() && PlayingComponent->IsPlaying());
			});
		});
	});

	Describe(TEXT("An automated import"), [this]()
	{
		It(TEXT("logs a wave over the length limit"), [this]()
		{
			SoundFactoryImportFailureSpecPrivate::FScopedConsoleVariable LengthLimit(TEXT("au.SoundWaveImportLengthLimitInSeconds"), TEXT("0.01"));
			if (!TestTrue(TEXT("Length limit cvar"), LengthLimit.IsValid()))
			{
				return;
			}
			ExpectFailureWithoutDialog(WriteWaveFile(MakeWave()), TEXT("over the limit of"));
		});

		It(TEXT("logs a sample loop that ends before it starts"), [this]()
		{
			AddExpectedError(TEXT("EndFrame must be greater than StartFrame"), EAutomationExpectedErrorFlags::Contains, 1);
			ExpectFailureWithoutDialog(WriteWaveFile(MakeWaveWithBackwardsLoop()), TEXT("Found sample loops with invalid start and end frames"));
		});

		It(TEXT("logs when sound wave import is disabled"), [this]()
		{
			SoundFactoryImportFailureSpecPrivate::FScopedConsoleVariable ImportEnabled(TEXT("au.EnableUserSoundwaveImport"), TEXT("0"));
			if (!TestTrue(TEXT("Import cvar"), ImportEnabled.IsValid()))
			{
				return;
			}
			ExpectFailureWithoutDialog(WriteWaveFile(MakeWave()), TEXT("Soundwave import is not allowed"));
		});

		It(TEXT("logs a cue suffix that isn't a valid package name"), [this]()
		{
			USoundFactory* Factory = NewObject<USoundFactory>();
			Factory->bAutoCreateCue = true;
			Factory->CuePackageSuffix = TEXT("_Cue.Bad");
			ExpectFailureWithoutDialog(WriteWaveFile(MakeWave()), TEXT("Import failed for"), Factory);
		});

		It(TEXT("logs a wave whose header has no channels"), [this]()
		{
			ExpectFailureWithoutDialog(WriteWaveFile(MakeWaveWithNoChannels()), TEXT("has no channels"));
		});

		It(TEXT("logs a wave whose header has a sample rate of zero"), [this]()
		{
			ExpectFailureWithoutDialog(WriteWaveFile(MakeWaveWithNoSampleRate()), TEXT("has a sample rate of zero"));
		});

		// The reimport manager doesn't mark the run unattended the way an automated import task does.
		// A reimport asks every reimport handler, and one of them loads a library ASan aborts on.
#if USING_ADDRESS_SANITISER
		xIt(TEXT("logs a reimport over the length limit"), [this]()
#else
		It(TEXT("logs a reimport over the length limit"), [this]()
#endif
		{
			USoundWave* Wave = ImportAutomated(WriteWaveFile(MakeWave()));
			if (!TestNotNull(TEXT("Imported wave"), Wave))
			{
				return;
			}
			SoundFactoryImportFailureSpecPrivate::FScopedConsoleVariable LengthLimit(TEXT("au.SoundWaveImportLengthLimitInSeconds"), TEXT("0.01"));
			if (!TestTrue(TEXT("Length limit cvar"), LengthLimit.IsValid()))
			{
				return;
			}
			AddExpectedError(TEXT("over the limit of"), EAutomationExpectedErrorFlags::Contains, 1);
			AddExpectedError(TEXT("Failed to import sound wave"), EAutomationExpectedErrorFlags::Contains, 1);
			SoundFactoryImportFailureSpecPrivate::FMessageDialogCounter Dialogs;
			TestFalse(TEXT("Reimported"), FReimportManager::Instance()->Reimport(Wave, false /* bAskForNewFileIfMissing */, false /* bShowNotification */, FString(), nullptr, INDEX_NONE, false /* bForceNewFile */, true /* bAutomated */));
			TestEqual(TEXT("Message dialogs"), Dialogs.GetCount(), 0);
		});

		It(TEXT("still imports a valid wave"), [this]()
		{
			SoundFactoryImportFailureSpecPrivate::FMessageDialogCounter Dialogs;
			TestNotNull(TEXT("Imported wave"), ImportAutomated(WriteWaveFile(MakeWave())));
			TestEqual(TEXT("Message dialogs"), Dialogs.GetCount(), 0);
		});
	});
}

#endif // WITH_DEV_AUTOMATION_TESTS
