// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#if WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR

#include "Audio.h"
#include "HAL/FileManager.h"
#include "HAL/IConsoleManager.h"
#include "InterchangeManager.h"
#include "Misc/AutomationTest.h"
#include "Misc/FileHelper.h"
#include "Misc/Guid.h"
#include "Misc/Paths.h"
#include "Misc/ScopeExit.h"
#include "Sound/SoundWave.h"
#include "UObject/Package.h"
#include "UObject/WeakObjectPtr.h"

namespace UE::Interchange::Private
{
	namespace
	{
		constexpr int32 SampleRate = 48000;

		bool WriteWaveFile(const FString& Filename, int32 NumChannels)
		{
			// A quarter second of low-level noise, so the factory's pop check has nothing to warn about.
			const int32 NumFrames = SampleRate / 4;
			TArray<int16> Samples;
			Samples.SetNumZeroed(NumFrames * NumChannels);
			for (int32 Frame = 1; Frame < NumFrames - 1; ++Frame)
			{
				for (int32 Channel = 0; Channel < NumChannels; ++Channel)
				{
					Samples[Frame * NumChannels + Channel] = static_cast<int16>((Frame * 31 + Channel * 17) % 64 - 32);
				}
			}

			TArray<uint8> WaveFile;
			SerializeWaveFile(WaveFile, reinterpret_cast<const uint8*>(Samples.GetData()), Samples.Num() * sizeof(int16), NumChannels, SampleRate);
			return FFileHelper::SaveArrayToFile(WaveFile, *Filename);
		}

		USoundWave* ImportWave(const FString& Filename, const FString& AssetName)
		{
			FImportAssetParameters ImportParameters;
			ImportParameters.bIsAutomated = true;
			ImportParameters.DestinationName = AssetName;
			TArray<UObject*> ImportedObjects;
			FScopedSourceData SourceData(Filename);
			UInterchangeManager::GetInterchangeManager().ImportAsset(TEXT("/Game/Automation/InterchangeAudioAmbisonics"), SourceData.GetSourceData(), ImportParameters, ImportedObjects);
			return ImportedObjects.Num() == 1 ? Cast<USoundWave>(ImportedObjects[0]) : nullptr;
		}
	}

	BEGIN_DEFINE_SPEC(
		FInterchangeAudioSoundWaveAmbisonicsSpec,
		"Audio.Interchange.SoundWaveFactory.Ambisonics",
		EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

		FString TestDirectory;
		IConsoleVariable* WavImport = nullptr;
		bool bWavImportWasEnabled = false;
		TArray<TWeakObjectPtr<USoundWave>> ImportedWaves;

		FString NewName(const TCHAR* Suffix = TEXT("")) const
		{
			return FString::Printf(TEXT("SW_Spec_%s%s"), *FGuid::NewGuid().ToString(EGuidFormats::Short), Suffix);
		}

	END_DEFINE_SPEC(FInterchangeAudioSoundWaveAmbisonicsSpec)

	void FInterchangeAudioSoundWaveAmbisonicsSpec::Define()
	{
		BeforeEach([this]()
		{
			TestDirectory = FPaths::Combine(FPaths::ProjectIntermediateDir(), TEXT("InterchangeAudioAmbisonicsTests"));
			IFileManager::Get().MakeDirectory(*TestDirectory, true);

			// Interchange only imports WAV files when this is on; otherwise the legacy factory takes them.
			WavImport = IConsoleManager::Get().FindConsoleVariable(TEXT("Interchange.FeatureFlags.Import.Audio.WAV"));
			if (TestNotNull(TEXT("WAV import setting"), WavImport))
			{
				bWavImportWasEnabled = WavImport->GetBool();
				WavImport->Set(true);
			}
		});

		AfterEach([this]()
		{
			// Imports leave dirty packages under /Game/Automation; drop them so nothing gets saved into the project.
			for (const TWeakObjectPtr<USoundWave>& Wave : ImportedWaves)
			{
				if (Wave.IsValid())
				{
					Wave->GetPackage()->SetDirtyFlag(false);
					Wave->ClearFlags(RF_Public | RF_Standalone);
					Wave->MarkAsGarbage();
				}
			}
			ImportedWaves.Reset();

			if (WavImport)
			{
				WavImport->Set(bWavImportWasEnabled);
			}
			IFileManager::Get().DeleteDirectory(*TestDirectory, false, true);
		});

		It(TEXT("makes a four-channel _ambix import ambisonic"), [this]()
		{
			const FString Name = NewName(TEXT("_ambix"));
			const FString Filename = FPaths::Combine(TestDirectory, Name + TEXT(".wav"));
			if (!TestTrue(TEXT("Write four-channel file"), WriteWaveFile(Filename, 4)))
			{
				return;
			}

			USoundWave* Wave = ImportWave(Filename, Name);
			ImportedWaves.Add(Wave);
			if (TestNotNull(TEXT("Imported wave"), Wave))
			{
				TestEqual(TEXT("Channels"), Wave->NumChannels, 4);
				TestTrue(TEXT("Ambisonic"), Wave->bIsAmbisonics);
			}
		});

		It(TEXT("clears ambisonics when an ambisonic wave is reimported from a six-channel file"), [this]()
		{
			const FString Name = NewName();
			const FString Filename = FPaths::Combine(TestDirectory, Name + TEXT(".wav"));
			if (!TestTrue(TEXT("Write six-channel file"), WriteWaveFile(Filename, 6)))
			{
				return;
			}

			USoundWave* Wave = ImportWave(Filename, Name);
			ImportedWaves.Add(Wave);
			if (!TestNotNull(TEXT("Imported wave"), Wave))
			{
				return;
			}
			// A wave can be ambisonic without the name tag, as when it was set by hand or imported by the legacy factory.
			Wave->bIsAmbisonics = true;

			FImportAssetParameters ReimportParameters;
			ReimportParameters.bIsAutomated = true;
			TArray<UObject*> ReimportedObjects;
			TestTrue(TEXT("Reimport"), UInterchangeManager::GetInterchangeManager().ReimportAsset(Wave, ReimportParameters, ReimportedObjects));
			TestEqual(TEXT("Channels"), Wave->NumChannels, 6);
			TestFalse(TEXT("Ambisonic"), Wave->bIsAmbisonics);
		});
	}
}

#endif // WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR
