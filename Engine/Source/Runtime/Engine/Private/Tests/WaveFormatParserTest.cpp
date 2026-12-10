// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "AudioWaveFormatParser.h"

BEGIN_DEFINE_SPEC(
	FWaveFormatParserSpec,
	TEXT("Audio.Engine.WaveFormatParser"),
	EAutomationTestFlags::EngineFilter | EAutomationTestFlags_ApplicationContextMask)

	static constexpr uint32 ChunkIdRiff = 0x46464952;
	static constexpr uint32 ChunkTypeWave = 0x45564157;
	static constexpr uint32 ChunkIdFmt = 0x20746D66;
	static constexpr uint32 ChunkIdFact = 0x74636166;
	static constexpr uint32 ChunkIdData = 0x61746164;
	static constexpr uint32 ChunkIdSmpl = 0x6C706D73;
	static constexpr uint32 ChunkIdList = 0x5453494C;
	static constexpr uint32 DataSize = 752;

	struct FChunkSpan
	{
		uint32 ChunkId;
		int32 Start;
	};

	TArray<uint8> Buffer;
	TArray<FChunkSpan> Chunks;

	void AppendBytes(const void* Data, SIZE_T NumBytes)
	{
		Buffer.Append(static_cast<const uint8*>(Data), static_cast<int32>(NumBytes));
	}

	void AppendChunk(uint32 ChunkId, uint32 DeclaredSize, const void* Data, SIZE_T NumBytes)
	{
		Chunks.Add({ ChunkId, Buffer.Num() });
		const FChunkHeader Header{ ChunkId, DeclaredSize };
		AppendBytes(&Header, sizeof(Header));
		AppendBytes(Data, NumBytes);
	}

	void BeginFile()
	{
		Buffer.Reset();
		Chunks.Reset();
		const FRiffWaveHeader Riff{ ChunkIdRiff, 0, ChunkTypeWave };
		AppendBytes(&Riff, sizeof(Riff));
	}

	static FFormatChunk MakeFormat()
	{
		FFormatChunk Format;
		FMemory::Memzero(Format);
		Format.FormatTag = 0xFFFE;
		Format.NumChannels = 2;
		Format.SamplesPerSec = 48000;
		Format.BlockAlign = 376;
		Format.SamplesPerBlock = 256;
		return Format;
	}

	void AppendFormat(uint32 DeclaredSize = sizeof(FFormatChunk))
	{
		const FFormatChunk Format = MakeFormat();
		AppendChunk(ChunkIdFmt, DeclaredSize, &Format, sizeof(Format));
	}

	void AppendFact()
	{
		const FFactChunk Fact{ 1024, 256, 512 };
		AppendChunk(ChunkIdFact, sizeof(Fact), &Fact, sizeof(Fact));
	}

	// The fixed part of a smpl chunk declaring SampleLoops, followed by NumLoopsWritten loops.
	void AppendSampleChunk(uint32 SampleLoops, int32 NumLoopsWritten)
	{
		FSampleChunk Sample;
		FMemory::Memzero(Sample);
		Sample.SampleLoops = SampleLoops;
		TArray<uint8> Payload(reinterpret_cast<const uint8*>(&Sample), static_cast<int32>(sizeof(FSampleChunk) - sizeof(Sample.SampleLoop)));
		for (int32 Index = 0; Index < NumLoopsWritten; ++Index)
		{
			const FSampleLoop Loop{ static_cast<uint32>(Index), 0, 10u + Index, 900u + Index, 0, 0 };
			Payload.Append(reinterpret_cast<const uint8*>(&Loop), static_cast<int32>(sizeof(Loop)));
		}
		AppendChunk(ChunkIdSmpl, Payload.Num(), Payload.GetData(), Payload.Num());
	}

	void AppendData(uint32 DeclaredSize = DataSize)
	{
		TArray<uint8> Payload;
		Payload.Init(0x5A, DataSize);
		AppendChunk(ChunkIdData, DeclaredSize, Payload.GetData(), Payload.Num());
	}

	void BuildValidFile()
	{
		BeginFile();
		AppendFormat();
		AppendFact();
		AppendSampleChunk(1, 1);
		AppendData();
	}

	uint32 GetDataStart() const
	{
		const FChunkSpan* Data = Chunks.FindByPredicate([](const FChunkSpan& Span) { return Span.ChunkId == ChunkIdData; });
		return static_cast<uint32>(Data->Start + sizeof(FChunkHeader));
	}

	bool Parse(int32 NumBytes, FWaveFormatInfo& OutHeader) const
	{
		return ParseWaveFormatHeader(Buffer.GetData(), NumBytes, OutHeader);
	}

	void ExpectParsedLikeTheValidFile(const FWaveFormatInfo& Header)
	{
		TestEqual(TEXT("Format tag"), Header.FmtChunk.FormatTag, static_cast<uint16>(0xFFFE));
		TestEqual(TEXT("Channels"), Header.FmtChunk.NumChannels, static_cast<uint16>(2));
		TestEqual(TEXT("Sample rate"), Header.FmtChunk.SamplesPerSec, 48000u);
		TestEqual(TEXT("Block align"), Header.FmtChunk.BlockAlign, static_cast<uint16>(376));
		TestEqual(TEXT("Total samples"), Header.FactChunk.TotalSamples, 1024u);
		TestEqual(TEXT("Data offset"), Header.DataStartOffset, GetDataStart());
		TestEqual(TEXT("Data size"), Header.DataChunkHeader.ChunkDataSize, DataSize);
	}

END_DEFINE_SPEC(FWaveFormatParserSpec)

void FWaveFormatParserSpec::Define()
{
	It(TEXT("parses a valid file"), [this]()
	{
		BuildValidFile();
		FWaveFormatInfo Header;
		TestTrue(TEXT("Parsed"), Parse(Buffer.Num(), Header));
		ExpectParsedLikeTheValidFile(Header);
		TestEqual(TEXT("Loops"), Header.SampleChunk.SampleLoops, 1u);
		TestEqual(TEXT("Loop start"), Header.SampleChunk.SampleLoop[0].Start, 10u);
		TestEqual(TEXT("Loop end"), Header.SampleChunk.SampleLoop[0].End, 900u);
	});

	It(TEXT("steps over the pad byte after an odd-sized chunk"), [this]()
	{
		AddExpectedMessage(TEXT("unknown RIFF chunk type"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 1);
		BeginFile();
		AppendFormat();
		AppendFact();
		const uint8 OddPayload[4] = { 'a', 'b', 'c', 0 };
		AppendChunk(ChunkIdList, 3, OddPayload, sizeof(OddPayload));
		AppendData();
		FWaveFormatInfo Header;
		TestTrue(TEXT("Parsed"), Parse(Buffer.Num(), Header));
		ExpectParsedLikeTheValidFile(Header);
	});

	It(TEXT("reads the next chunk straight after an odd-sized chunk written without its pad byte"), [this]()
	{
		AddExpectedMessage(TEXT("unknown RIFF chunk type"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 1);
		BeginFile();
		AppendFormat();
		AppendFact();
		const uint8 OddPayload[3] = { 'a', 'b', 'c' };
		AppendChunk(ChunkIdList, 3, OddPayload, sizeof(OddPayload));
		AppendData();
		FWaveFormatInfo Header;
		TestTrue(TEXT("Parsed"), Parse(Buffer.Num(), Header));
		ExpectParsedLikeTheValidFile(Header);
	});

	It(TEXT("parses a buffer that ends inside the data, as a streamed first chunk does"), [this]()
	{
		BuildValidFile();
		FWaveFormatInfo Header;
		TestTrue(TEXT("Parsed"), Parse(GetDataStart() + 10, Header));
		ExpectParsedLikeTheValidFile(Header);
	});

	It(TEXT("fails on a cut inside any chunk before the data, and parses up to a cut between chunks"), [this]()
	{
		AddExpectedMessage(TEXT("Failed to parse wave format header"), ELogVerbosity::Error, EAutomationExpectedMessageFlags::Contains, 0);
		BuildValidFile();
		for (int32 NumBytes = sizeof(FRiffWaveHeader); NumBytes < static_cast<int32>(GetDataStart()); ++NumBytes)
		{
			const bool bAtChunkStart = Chunks.ContainsByPredicate([NumBytes](const FChunkSpan& Span) { return Span.Start == NumBytes; });
			FWaveFormatInfo Header;
			TestEqual(FString::Printf(TEXT("Parsed when cut at %d"), NumBytes), Parse(NumBytes, Header), bAtChunkStart);
			TestEqual(FString::Printf(TEXT("Data offset when cut at %d"), NumBytes), Header.DataStartOffset, 0u);
		}
	});

	It(TEXT("keeps the first two loops of a smpl chunk that declares more"), [this]()
	{
		BeginFile();
		AppendFormat();
		AppendFact();
		AppendSampleChunk(MAX_uint32, 3);
		AppendData();
		FWaveFormatInfo Header;
		TestTrue(TEXT("Parsed"), Parse(Buffer.Num(), Header));
		ExpectParsedLikeTheValidFile(Header);
		TestEqual(TEXT("Declared loops"), Header.SampleChunk.SampleLoops, MAX_uint32);
		TestEqual(TEXT("Second loop start"), Header.SampleChunk.SampleLoop[1].Start, 11u);
	});

	It(TEXT("fails on a smpl chunk too short for the loops it declares"), [this]()
	{
		AddExpectedMessage(TEXT("\"smpl\" chunk is truncated"), ELogVerbosity::Error, EAutomationExpectedMessageFlags::Contains, 1);
		BeginFile();
		AppendFormat();
		AppendFact();
		AppendSampleChunk(2, 1);
		AppendData();
		FWaveFormatInfo Header;
		TestFalse(TEXT("Parsed"), Parse(Buffer.Num(), Header));
	});

	It(TEXT("fails on a fmt chunk declared shorter than its fields"), [this]()
	{
		AddExpectedMessage(TEXT("\"fmt \" chunk is truncated"), ELogVerbosity::Error, EAutomationExpectedMessageFlags::Contains, 1);
		BeginFile();
		AppendFormat(16);
		AppendData();
		FWaveFormatInfo Header;
		TestFalse(TEXT("Parsed"), Parse(Buffer.Num(), Header));
	});

	It(TEXT("fails on a chunk other than data that is larger than the rest of the buffer"), [this]()
	{
		AddExpectedMessage(TEXT("unknown RIFF chunk type"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 2);
		AddExpectedMessage(TEXT("larger than the remaining"), ELogVerbosity::Error, EAutomationExpectedMessageFlags::Contains, 2);
		for (const uint32 DeclaredSizeOffset : { 0u, 1u })
		{
			BeginFile();
			AppendFormat();
			AppendFact();
			const uint32 DataStart = static_cast<uint32>(Buffer.Num() + sizeof(FChunkHeader));
			// A size that lands back on the fmt chunk, then one that's merely large.
			const uint32 DeclaredSize = DeclaredSizeOffset == 0 ? static_cast<uint32>(sizeof(FRiffWaveHeader)) - DataStart : DataSize * 4;
			AppendChunk(ChunkIdList, DeclaredSize, nullptr, 0);
			AppendData();
			FWaveFormatInfo Header;
			TestFalse(FString::Printf(TEXT("Parsed with size %u"), DeclaredSize), Parse(Buffer.Num(), Header));
		}
	});

	It(TEXT("parses a valid file followed by a pad byte"), [this]()
	{
		BuildValidFile();
		Buffer.Add(0);
		FWaveFormatInfo Header;
		TestTrue(TEXT("Parsed"), Parse(Buffer.Num(), Header));
		ExpectParsedLikeTheValidFile(Header);
	});

	It(TEXT("reads a smpl chunk after the data, and parses without it when the buffer ends in the data"), [this]()
	{
		BeginFile();
		AppendFormat();
		AppendFact();
		AppendData();
		AppendSampleChunk(1, 1);
		FWaveFormatInfo Header;
		TestTrue(TEXT("Parsed"), Parse(Buffer.Num(), Header));
		ExpectParsedLikeTheValidFile(Header);
		TestEqual(TEXT("Loop start"), Header.SampleChunk.SampleLoop[0].Start, 10u);

		FWaveFormatInfo Streamed;
		TestTrue(TEXT("Parsed streamed"), Parse(GetDataStart() + 10, Streamed));
		ExpectParsedLikeTheValidFile(Streamed);
		TestEqual(TEXT("Loops when streamed"), Streamed.SampleChunk.SampleLoops, 0u);
	});

	It(TEXT("stops at a data chunk larger than the buffer"), [this]()
	{
		BeginFile();
		AppendFormat();
		AppendFact();
		AppendData(MAX_uint32);
		FWaveFormatInfo Header;
		TestTrue(TEXT("Parsed"), Parse(Buffer.Num(), Header));
		TestEqual(TEXT("Data offset"), Header.DataStartOffset, GetDataStart());
	});

	It(TEXT("skips an unknown chunk before fmt by its own size"), [this]()
	{
		AddExpectedMessage(TEXT("unknown RIFF chunk type"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 1);
		BeginFile();
		const uint8 ListPayload[10] = {};
		AppendChunk(ChunkIdList, sizeof(ListPayload), ListPayload, sizeof(ListPayload));
		AppendFormat();
		AppendFact();
		AppendData();
		FWaveFormatInfo Header;
		TestTrue(TEXT("Parsed"), Parse(Buffer.Num(), Header));
		ExpectParsedLikeTheValidFile(Header);
	});

	It(TEXT("skips the unread part of a fmt chunk declared longer than its fields"), [this]()
	{
		BeginFile();
		const FFormatChunk Format = MakeFormat();
		TArray<uint8> Payload(reinterpret_cast<const uint8*>(&Format), static_cast<int32>(sizeof(Format)));
		Payload.AddZeroed(8);
		AppendChunk(ChunkIdFmt, Payload.Num(), Payload.GetData(), Payload.Num());
		AppendFact();
		AppendData();
		FWaveFormatInfo Header;
		TestTrue(TEXT("Parsed"), Parse(Buffer.Num(), Header));
		ExpectParsedLikeTheValidFile(Header);
	});
}

#endif // WITH_DEV_AUTOMATION_TESTS
