// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "HAL/FileManager.h"
#include "Misc/FileHelper.h"
#include "Misc/Guid.h"
#include "Misc/Optional.h"
#include "Misc/Paths.h"
#include "SoundFileIO/SoundFile.h"
#include "SoundFileIO/SoundFileIOEnums.h"
#include "SoundFileIO/SoundFileIOManager.h"

BEGIN_DEFINE_SPEC(
	FSoundFileChannelMapSpec,
	TEXT("Audio.SoundFileIO.ChannelMap"),
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

	using ESpeaker = Audio::ESoundFileChannelMap::Type;

	// Core Audio layout tags: the tag in the high 16 bits, its channel count in the low.
	static constexpr uint32 LayoutTagStereo = (101u << 16) | 2;
	static constexpr uint32 LayoutTagMpeg40A = (116u << 16) | 4;
	static constexpr uint32 LayoutTagMpeg50A = (117u << 16) | 5;
	static constexpr int32 NumFrames = 64;

	static void AppendBigEndian(TArray<uint8>& Bytes, uint32 Value, int32 NumBytes)
	{
		for (int32 Shift = (NumBytes - 1) * 8; Shift >= 0; Shift -= 8)
		{
			Bytes.Add(static_cast<uint8>(Value >> Shift));
		}
	}

	static void AppendChunk(TArray<uint8>& Bytes, const char* ChunkId, const TArray<uint8>& Payload)
	{
		Bytes.Append(reinterpret_cast<const uint8*>(ChunkId), 4);
		AppendBigEndian(Bytes, Payload.Num(), 4);
		Bytes.Append(Payload);
	}

	// A 16-bit, 48 kHz AIFF of silence with a CHAN chunk declaring LayoutTag, before or after its COMM chunk, optionally a
	// second CHAN after both, and NumLeadingChunks small application chunks ahead of them.
	static TArray<uint8> MakeAiff(int32 NumChannels, uint32 LayoutTag, bool bLayoutBeforeFormat, TOptional<uint32> SecondLayoutTag = {}, int32 NumLeadingChunks = 0)
	{
		TArray<uint8> Format;
		AppendBigEndian(Format, NumChannels, 2);
		AppendBigEndian(Format, NumFrames, 4);
		AppendBigEndian(Format, 16, 2);
		const uint8 SampleRate48k[10] = { 0x40, 0x0E, 0xBB, 0x80, 0, 0, 0, 0, 0, 0 };
		Format.Append(SampleRate48k, UE_ARRAY_COUNT(SampleRate48k));

		TArray<uint8> Layout;
		AppendBigEndian(Layout, LayoutTag, 4);
		AppendBigEndian(Layout, 0, 4);
		AppendBigEndian(Layout, 0, 4);

		TArray<uint8> SoundData;
		AppendBigEndian(SoundData, 0, 4);
		AppendBigEndian(SoundData, 0, 4);
		SoundData.AddZeroed(NumFrames * NumChannels * 2);

		TArray<uint8> Chunks;
		const TArray<uint8> Application = { 0, 0 };
		for (int32 Index = 0; Index < NumLeadingChunks; ++Index)
		{
			AppendChunk(Chunks, "APPL", Application);
		}
		AppendChunk(Chunks, bLayoutBeforeFormat ? "CHAN" : "COMM", bLayoutBeforeFormat ? Layout : Format);
		AppendChunk(Chunks, bLayoutBeforeFormat ? "COMM" : "CHAN", bLayoutBeforeFormat ? Format : Layout);
		if (SecondLayoutTag.IsSet())
		{
			TArray<uint8> SecondLayout;
			AppendBigEndian(SecondLayout, SecondLayoutTag.GetValue(), 4);
			AppendBigEndian(SecondLayout, 0, 4);
			AppendBigEndian(SecondLayout, 0, 4);
			AppendChunk(Chunks, "CHAN", SecondLayout);
		}
		AppendChunk(Chunks, "SSND", SoundData);

		TArray<uint8> File;
		File.Append(reinterpret_cast<const uint8*>("FORM"), 4);
		AppendBigEndian(File, Chunks.Num() + 4, 4);
		File.Append(reinterpret_cast<const uint8*>("AIFF"), 4);
		File.Append(Chunks);
		return File;
	}

	TArray<ESpeaker> ReadChannelMapFromMemory(const TArray<uint8>& File)
	{
		// Spare capacity past the file, which the reader must not treat as part of it.
		TArray<uint8> Data;
		Data.Reserve(File.Num() + 256);
		Data.Append(File);

		Audio::FSoundFileIOManager SoundFileIOManager;
		TSharedPtr<Audio::ISoundFileReader> Reader = SoundFileIOManager.CreateSoundDataReader();
		TArray<ESpeaker> ChannelMap;
		if (TestTrue(TEXT("Reader init"), Reader->Init(&Data) == Audio::ESoundFileError::Type::NONE))
		{
			Audio::FSoundFileDescription FileDescription;
			Reader->GetDescription(FileDescription, ChannelMap);
			Reader->Release();
		}
		return ChannelMap;
	}

	TArray<ESpeaker> ReadChannelMapFromFile(const TArray<uint8>& File)
	{
		const FString FilePath = FPaths::ConvertRelativePathToFull(FPaths::AutomationTransientDir() / FString::Printf(TEXT("ChannelMap_%s.aiff"), *FGuid::NewGuid().ToString()));
		TArray<ESpeaker> ChannelMap;
		if (TestTrue(TEXT("Wrote file"), FFileHelper::SaveArrayToFile(File, *FilePath)))
		{
			Audio::FSoundFileIOManager SoundFileIOManager;
			Audio::FSoundFileDescription FileDescription;
			TestTrue(TEXT("Read description"), SoundFileIOManager.GetSoundFileDescription(FilePath, FileDescription, ChannelMap));
			IFileManager::Get().Delete(*FilePath);
		}
		return ChannelMap;
	}

	void ExpectChannelMap(const TArray<ESpeaker>& ChannelMap, const TArray<ESpeaker>& Expected)
	{
		if (TestEqual(TEXT("Channels"), ChannelMap.Num(), Expected.Num()))
		{
			for (int32 Channel = 0; Channel < Expected.Num(); ++Channel)
			{
				TestEqual(FString::Printf(TEXT("Speaker for channel %d"), Channel), Audio::ESoundFileChannelMap::ToString(ChannelMap[Channel]), Audio::ESoundFileChannelMap::ToString(Expected[Channel]));
			}
		}
	}

END_DEFINE_SPEC(FSoundFileChannelMapSpec)

void FSoundFileChannelMapSpec::Define()
{
	// As libsndfile's layout table orders it.
	const TArray<ESpeaker> Mpeg40A = { ESpeaker::CENTER, ESpeaker::LEFT, ESpeaker::RIGHT, ESpeaker::BACK_CENTER };
	const TArray<ESpeaker> DefaultQuad = { ESpeaker::LEFT, ESpeaker::RIGHT, ESpeaker::BACK_LEFT, ESpeaker::BACK_RIGHT };
	const TArray<ESpeaker> DefaultFivePointZero = { ESpeaker::LEFT, ESpeaker::RIGHT, ESpeaker::CENTER, ESpeaker::SIDE_LEFT, ESpeaker::SIDE_RIGHT };

	Describe(TEXT("AIFF in memory"), [this, Mpeg40A, DefaultQuad, DefaultFivePointZero]()
	{
		It(TEXT("uses the layout of a CHAN chunk after COMM"), [this, Mpeg40A]()
		{
			ExpectChannelMap(ReadChannelMapFromMemory(MakeAiff(4, LayoutTagMpeg40A, false)), Mpeg40A);
		});

		It(TEXT("uses the default layout when CHAN comes before COMM"), [this, DefaultQuad]()
		{
			ExpectChannelMap(ReadChannelMapFromMemory(MakeAiff(4, LayoutTagMpeg40A, true)), DefaultQuad);
		});

		It(TEXT("uses the layout of a CHAN chunk after many other chunks"), [this, Mpeg40A]()
		{
			ExpectChannelMap(ReadChannelMapFromMemory(MakeAiff(4, LayoutTagMpeg40A, false, {}, 70)), Mpeg40A);
		});

		It(TEXT("uses the default layout when the CHAN layout has fewer channels than the file"), [this, DefaultQuad]()
		{
			ExpectChannelMap(ReadChannelMapFromMemory(MakeAiff(4, LayoutTagStereo, false)), DefaultQuad);
		});

		It(TEXT("uses the default layout when a later CHAN has fewer channels than the file"), [this, DefaultQuad]()
		{
			ExpectChannelMap(ReadChannelMapFromMemory(MakeAiff(4, LayoutTagMpeg40A, false, LayoutTagStereo)), DefaultQuad);
		});

		It(TEXT("reads a 5-channel file with CHAN before COMM using the default layout"), [this, DefaultFivePointZero]()
		{
			ExpectChannelMap(ReadChannelMapFromMemory(MakeAiff(5, LayoutTagMpeg50A, true)), DefaultFivePointZero);
		});
	});

	Describe(TEXT("AIFF on disk"), [this, Mpeg40A, DefaultQuad]()
	{
		It(TEXT("uses the layout of a CHAN chunk after COMM"), [this, Mpeg40A]()
		{
			ExpectChannelMap(ReadChannelMapFromFile(MakeAiff(4, LayoutTagMpeg40A, false)), Mpeg40A);
		});

		It(TEXT("uses the default layout when CHAN comes before COMM"), [this, DefaultQuad]()
		{
			ExpectChannelMap(ReadChannelMapFromFile(MakeAiff(4, LayoutTagMpeg40A, true)), DefaultQuad);
		});
	});
}

#endif // WITH_DEV_AUTOMATION_TESTS
