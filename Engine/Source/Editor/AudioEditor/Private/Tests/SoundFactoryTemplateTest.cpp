// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Audio.h"
#include "AudioAssetEditorSubsystem.h"
#include "Editor.h"
#include "HAL/FileManager.h"
#include "Misc/FileHelper.h"
#include "Misc/Guid.h"
#include "Misc/Paths.h"
#include "ObjectTools.h"
#include "Sound/SoundWave.h"

BEGIN_DEFINE_SPEC(
	FSoundFactoryTemplateSpec,
	TEXT("Audio.Editor.SoundFactory.Template"),
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

	static constexpr int32 WaveSampleRate = 48000;
	static constexpr int32 NumFrames = 4800;

	TArray<TWeakObjectPtr<USoundWave>> CreatedWaves;
	TArray<FString> TempFiles;

	FString WriteWaveFile(int32 NumChannels)
	{
		TArray<int16> Samples;
		Samples.SetNumZeroed(NumFrames * NumChannels);
		TArray<uint8> FileData;
		SerializeWaveFile(FileData, reinterpret_cast<const uint8*>(Samples.GetData()), Samples.Num() * Samples.GetTypeSize(), NumChannels, WaveSampleRate);

		const FString File = FPaths::ConvertRelativePathToFull(FPaths::CreateTempFilename(*FPaths::AutomationTransientDir(), TEXT("SoundFactoryTemplateSpec"), TEXT(".wav")));
		TestTrue(TEXT("Write wave file"), FFileHelper::SaveArrayToFile(FileData, *File));
		TempFiles.Add(File);
		return File;
	}

	USoundWave* Import(int32 NumChannels, USoundWave* Template)
	{
		const FString AssetName = FString::Printf(TEXT("SW_Spec_%s"), *FGuid::NewGuid().ToString(EGuidFormats::Short));
		USoundWave* Wave = GEditor->GetEditorSubsystem<UAudioAssetEditorSubsystem>()->ImportSoundWave(WriteWaveFile(NumChannels), TEXT("/Game/SoundFactoryTemplateSpec"), AssetName, Template);
		TestNotNull(TEXT("Imported wave"), Wave);
		CreatedWaves.Add(Wave);
		return Wave;
	}

	USoundWave* ImportAmbisonicTemplate()
	{
		USoundWave* Template = Import(4, nullptr);
		if (Template)
		{
			Template->bIsAmbisonics = true;
		}
		return Template;
	}

END_DEFINE_SPEC(FSoundFactoryTemplateSpec)

void FSoundFactoryTemplateSpec::Define()
{
	AfterEach([this]()
	{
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

	Describe(TEXT("An ambisonic template"), [this]()
	{
		for (const int32 NumChannels : { 1, 2, 6, 8 })
		{
			It(FString::Printf(TEXT("doesn't make a %d-channel file ambisonic"), NumChannels), [this, NumChannels]()
			{
				USoundWave* Template = ImportAmbisonicTemplate();
				if (!Template)
				{
					return;
				}
				USoundWave* Wave = Import(NumChannels, Template);
				if (!Wave)
				{
					return;
				}
				TestFalse(TEXT("Ambisonics"), static_cast<bool>(Wave->bIsAmbisonics));
				TestEqual(TEXT("Channels"), Wave->NumChannels, NumChannels);
			});
		}

		It(TEXT("still passes its ambisonics to a four-channel file"), [this]()
		{
			USoundWave* Template = ImportAmbisonicTemplate();
			if (!Template)
			{
				return;
			}
			USoundWave* Wave = Import(4, Template);
			if (!Wave)
			{
				return;
			}
			TestTrue(TEXT("Ambisonics"), static_cast<bool>(Wave->bIsAmbisonics));
		});
	});
}

#endif // WITH_DEV_AUTOMATION_TESTS
