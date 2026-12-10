// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Audio.h"
#include "AudioEditorModule.h"
#include "HAL/FileManager.h"
#include "Misc/FileHelper.h"
#include "Misc/Guid.h"
#include "Misc/Paths.h"
#include "ObjectTools.h"
#include "Serialization/BulkData.h"
#include "Sound/SoundWave.h"
#include "UObject/Package.h"

// Pins down where today's importer puts each WAV channel and the order the cook interleaves them in, so the planned
// channel-order changes can show exactly what they change.
BEGIN_DEFINE_SPEC(
	FSoundWaveChannelOrderSpec,
	TEXT("Audio.Editor.SoundWaveChannelOrder"),
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

	static constexpr int32 SampleRate = 48000;
	static constexpr int32 NumFrames = 4800;

	// WAVEFORMATEXTENSIBLE dwChannelMask values.
	static constexpr uint32 MaskQuad = 0x33;			// FL FR BL BR
	static constexpr uint32 Mask5Point1Back = 0x3F;	// FL FR FC LFE BL BR
	static constexpr uint32 Mask5Point1Side = 0x60F;	// FL FR FC LFE SL SR
	static constexpr uint32 Mask7Point1 = 0x63F;		// FL FR FC LFE BL BR SL SR

	TArray<FString> TempFiles;
	TArray<TWeakObjectPtr<USoundWave>> Created;

	// Every frame of file channel N holds (N + 1) * 1000, so a sample identifies the channel it came from.
	static int16 ChannelValue(int32 FileChannel)
	{
		return static_cast<int16>((FileChannel + 1) * 1000);
	}

	static void AppendBytes(TArray<uint8>& Out, const void* Data, int32 NumBytes)
	{
		Out.Append(static_cast<const uint8*>(Data), NumBytes);
	}

	template<typename T>
	static void Append(TArray<uint8>& Out, T Value)
	{
		AppendBytes(Out, &Value, sizeof(T));
	}

	static TArray<uint8> MakeExtensibleWave(int32 NumChannels, uint32 ChannelMask)
	{
		const uint32 DataSize = NumFrames * NumChannels * sizeof(int16);
		const uint16 BlockAlign = static_cast<uint16>(NumChannels * sizeof(int16));

		TArray<uint8> Wave;
		AppendBytes(Wave, "RIFF", 4);
		Append<uint32>(Wave, 4 + (8 + 40) + (8 + DataSize));
		AppendBytes(Wave, "WAVE", 4);

		AppendBytes(Wave, "fmt ", 4);
		Append<uint32>(Wave, 40);
		Append<uint16>(Wave, 0xFFFE);
		Append<uint16>(Wave, static_cast<uint16>(NumChannels));
		Append<uint32>(Wave, SampleRate);
		Append<uint32>(Wave, SampleRate * BlockAlign);
		Append<uint16>(Wave, BlockAlign);
		Append<uint16>(Wave, 16);
		Append<uint16>(Wave, 22);
		Append<uint16>(Wave, 16);
		Append<uint32>(Wave, ChannelMask);
		// KSDATAFORMAT_SUBTYPE_PCM
		static constexpr uint8 PcmSubformat[16] = { 0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 0x10, 0x00, 0x80, 0x00, 0x00, 0xAA, 0x00, 0x38, 0x9B, 0x71 };
		AppendBytes(Wave, PcmSubformat, sizeof(PcmSubformat));

		AppendBytes(Wave, "data", 4);
		Append<uint32>(Wave, DataSize);
		for (int32 Frame = 0; Frame < NumFrames; ++Frame)
		{
			for (int32 Channel = 0; Channel < NumChannels; ++Channel)
			{
				Append<int16>(Wave, ChannelValue(Channel));
			}
		}
		return Wave;
	}

	USoundWave* Import(int32 NumChannels, uint32 ChannelMask)
	{
		const FString Name = FString::Printf(TEXT("SW_ChannelOrder_%s"), *FGuid::NewGuid().ToString(EGuidFormats::Short));
		const FString File = FPaths::ConvertRelativePathToFull(FPaths::AutomationTransientDir() / Name + TEXT(".wav"));
		if (!TestTrue(TEXT("Wrote test wave"), FFileHelper::SaveArrayToFile(MakeExtensibleWave(NumChannels, ChannelMask), *File)))
		{
			return nullptr;
		}
		TempFiles.Add(File);

		UPackage* Package = CreatePackage(*(FString(TEXT("/Game/SoundWaveChannelOrderSpec/")) + Name));
		USoundWave* Wave = FModuleManager::LoadModuleChecked<IAudioEditorModule>("AudioEditor").ImportSoundWave(Package, Name, File);
		Created.Add(Wave);
		TestNotNull(TEXT("Imported wave"), Wave);
		return Wave;
	}

	// Expects the imported slots, in speaker order, and the file channel stored in each.
	void ExpectImportedSlots(const USoundWave& Wave, const TArray<EAudioSpeakers>& ExpectedSlots, const TArray<int32>& ExpectedFileChannels)
	{
		TArray<uint8> Pcm;
		uint32 OutSampleRate = 0;
		TArray<EAudioSpeakers> Slots;
		if (!TestTrue(TEXT("Read imported data"), Wave.GetImportedSoundWaveData(Pcm, OutSampleRate, Slots)))
		{
			return;
		}

		auto ToString = [](const TArray<EAudioSpeakers>& InSlots)
		{
			return FString::JoinBy(InSlots, TEXT(" "), [](EAudioSpeakers Slot) { return FString::FromInt(Slot); });
		};
		TestTrue(FString::Printf(TEXT("Imported slots [%s] are [%s]"), *ToString(Slots), *ToString(ExpectedSlots)), Slots == ExpectedSlots);
		const int16* Frame = reinterpret_cast<const int16*>(Pcm.GetData()) + (NumFrames / 2) * Slots.Num();
		for (int32 Index = 0; Index < FMath::Min(Slots.Num(), ExpectedFileChannels.Num()); ++Index)
		{
			TestEqual(FString::Printf(TEXT("Slot %d holds file channel"), Index), static_cast<int32>(Frame[Index]), static_cast<int32>(ChannelValue(ExpectedFileChannels[Index])));
		}
	}

	// Expects the cooked PCM's interleave order, as file channels.
	void ExpectCookedOrder(USoundWave& Wave, const TArray<int32>& ExpectedFileChannels)
	{
		// The wave's compression type picks the encoder, whatever format is asked for.
		Wave.LoadingBehavior = ESoundWaveLoadingBehavior::ForceInline;
		Wave.SetSoundAssetCompressionType(ESoundAssetCompressionType::PCM);
		FByteBulkData* Cooked = Wave.GetCompressedData(TEXT("PCM"));
		if (Cooked == nullptr || Cooked->GetBulkDataSize() == 0)
		{
			AddError(TEXT("The wave cooked to no PCM data"));
			return;
		}

		const uint8* CookedData = static_cast<const uint8*>(Cooked->LockReadOnly());
		FWaveModInfo Info;
		if (TestTrue(TEXT("Cooked PCM is a wave file"), Info.ReadWaveInfo(CookedData, static_cast<int32>(Cooked->GetBulkDataSize()))))
		{
			const int32 NumChannels = *Info.pChannels;
			TestEqual(TEXT("Cooked channels"), NumChannels, ExpectedFileChannels.Num());
			const int16* Frame = reinterpret_cast<const int16*>(Info.SampleDataStart) + (NumFrames / 2) * NumChannels;
			for (int32 Index = 0; Index < FMath::Min(NumChannels, ExpectedFileChannels.Num()); ++Index)
			{
				TestEqual(FString::Printf(TEXT("Cooked channel %d holds file channel"), Index), static_cast<int32>(Frame[Index]), static_cast<int32>(ChannelValue(ExpectedFileChannels[Index])));
			}
		}
		Cooked->Unlock();
	}

END_DEFINE_SPEC(FSoundWaveChannelOrderSpec)

void FSoundWaveChannelOrderSpec::Define()
{
	AfterEach([this]()
	{
		TArray<UObject*> ToDelete;
		for (const TWeakObjectPtr<USoundWave>& Wave : Created)
		{
			if (Wave.IsValid())
			{
				ToDelete.Add(Wave.Get());
			}
		}
		ObjectTools::ForceDeleteObjects(ToDelete, false /* bShowConfirmation */);
		Created.Reset();

		for (const FString& File : TempFiles)
		{
			IFileManager::Get().Delete(*File);
		}
		TempFiles.Reset();
	});

	Describe(TEXT("Import"), [this]()
	{
		It(TEXT("puts quad back channels in the surround slots"), [this]()
		{
			if (USoundWave* Wave = Import(4, MaskQuad))
			{
				ExpectImportedSlots(*Wave, { SPEAKER_FrontLeft, SPEAKER_FrontRight, SPEAKER_LeftSurround, SPEAKER_RightSurround }, { 0, 1, 2, 3 });
			}
		});

		It(TEXT("puts six-channel back pair in the surround slots"), [this]()
		{
			if (USoundWave* Wave = Import(6, Mask5Point1Back))
			{
				ExpectImportedSlots(*Wave, { SPEAKER_FrontLeft, SPEAKER_FrontRight, SPEAKER_FrontCenter, SPEAKER_LowFrequency, SPEAKER_LeftSurround, SPEAKER_RightSurround }, { 0, 1, 2, 3, 4, 5 });
			}
		});

		It(TEXT("ignores the channel mask, so six-channel side pair lands in the same slots"), [this]()
		{
			if (USoundWave* Wave = Import(6, Mask5Point1Side))
			{
				ExpectImportedSlots(*Wave, { SPEAKER_FrontLeft, SPEAKER_FrontRight, SPEAKER_FrontCenter, SPEAKER_LowFrequency, SPEAKER_LeftSurround, SPEAKER_RightSurround }, { 0, 1, 2, 3, 4, 5 });
			}
		});

		It(TEXT("puts eight-channel back pair in the surround slots and side pair in the back slots"), [this]()
		{
			if (USoundWave* Wave = Import(8, Mask7Point1))
			{
				ExpectImportedSlots(
					*Wave,
					{ SPEAKER_FrontLeft, SPEAKER_FrontRight, SPEAKER_FrontCenter, SPEAKER_LowFrequency, SPEAKER_LeftSurround, SPEAKER_RightSurround, SPEAKER_LeftBack, SPEAKER_RightBack },
					{ 0, 1, 2, 3, 4, 5, 6, 7 });
			}
		});
	});

	Describe(TEXT("Cook"), [this]()
	{
		It(TEXT("interleaves quad in file order"), [this]()
		{
			if (USoundWave* Wave = Import(4, MaskQuad))
			{
				ExpectCookedOrder(*Wave, { 0, 1, 2, 3 });
			}
		});

		It(TEXT("interleaves six channels in file order"), [this]()
		{
			if (USoundWave* Wave = Import(6, Mask5Point1Back))
			{
				ExpectCookedOrder(*Wave, { 0, 1, 2, 3, 4, 5 });
			}
		});

		It(TEXT("interleaves eight channels in file order"), [this]()
		{
			if (USoundWave* Wave = Import(8, Mask7Point1))
			{
				ExpectCookedOrder(*Wave, { 0, 1, 2, 3, 4, 5, 6, 7 });
			}
		});
	});
}

#endif // WITH_DEV_AUTOMATION_TESTS
