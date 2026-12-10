// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AudioWaveFormatParser.h"
#include "Audio.h"

// AT9 is an "extensible" type wave format

// Chunk IDs and Type identifiers
#define CHUNK_ID_RIFF			(0x46464952)	// "RIFF"
#define CHUNK_TYPE_WAVE			(0x45564157)	// "WAVE"
#define CHUNK_ID_FMT			(0x20746D66)	// "fmt "
#define CHUNK_ID_FACT			(0x74636166)	// "fact"
#define CHUNK_ID_DATA			(0x61746164)	// "data"
#define CHUNK_ID_SMPL			(0x6C706D73)	// "smpl"
#define STREAM_LOOPINFO_MAX		(2)

static_assert(STREAM_LOOPINFO_MAX == UE_ARRAY_COUNT(FSampleChunk::SampleLoop));
static_assert(STRUCT_OFFSET(FSampleChunk, SampleLoop) == sizeof(FSampleChunk) - sizeof(FSampleChunk::SampleLoop));


namespace UE::AudioWaveFormatParser::Private
{
	bool ReadBytes(const uint8* Buffer, uint32 BufferSize, uint32 Offset, uint32 NumBytes, void* OutData)
	{
		if (Offset > BufferSize || NumBytes > BufferSize - Offset)
		{
			return false;
		}
		FMemory::Memcpy(OutData, Buffer + Offset, NumBytes);
		return true;
	}

	// Reads the start of a chunk's data.
	bool ReadChunkData(
		const uint8* Buffer,
		uint32 BufferSize,
		uint32 Offset,
		uint32 ChunkDataSize,
		uint32 NumBytes,
		void* OutData,
		const TCHAR* ChunkName)
	{
		if (ChunkDataSize < NumBytes || !ReadBytes(Buffer, BufferSize, Offset, NumBytes, OutData))
		{
			UE_LOGF(LogAudio, Error, "Failed to parse wave format header. The \"%ls\" chunk is truncated.", ChunkName);
			return false;
		}
		return true;
	}
}

bool ParseWaveFormatHeader(const uint8* InSrcBufferData, uint32 InSrcBufferDataSize, FWaveFormatInfo& OutHeader)
{
	using namespace UE::AudioWaveFormatParser::Private;

	if (!InSrcBufferData || InSrcBufferDataSize < sizeof(OutHeader.RiffWaveHeader))
	{
		UE_LOGF(LogAudio, Error, "Failed to parse wave format header. Buffer data was null or empty.");
		return false;
	}

	OutHeader.DataStartOffset = 0;

	uint32 CurrByte = 0;

	// first get the RIFF chunk to make sure we have the correct file type
	FMemory::Memcpy(&OutHeader.RiffWaveHeader, &InSrcBufferData[CurrByte], sizeof(OutHeader.RiffWaveHeader));

	CurrByte += sizeof(OutHeader.RiffWaveHeader);

	// Check for "RIFF" in the ChunkID
	if (OutHeader.RiffWaveHeader.ChunkId != CHUNK_ID_RIFF)
	{
		UE_LOGF(LogAudio, Error, "Beginning of wave file was not \"RIFF\"");
		return false;
	}

	// Check to see if we've found the "WAVE" chunk (apparently there could be more than one "RIFF" chunk?)
	if (OutHeader.RiffWaveHeader.TypeId != CHUNK_TYPE_WAVE)
	{
		UE_LOGF(LogAudio, Error, "First wave RIFF chunk is not a \"WAVE\" type");
		return false;
	}

	// Now read the other chunk headers to get file information
	while (CurrByte < InSrcBufferDataSize)
	{
		// Read the next chunk header
		FChunkHeader ChunkHeader;
		if (!ReadBytes(InSrcBufferData, InSrcBufferDataSize, CurrByte, sizeof(FChunkHeader), &ChunkHeader))
		{
			// Bytes trailing the data chunk, such as a pad byte, aren't a chunk.
			if (OutHeader.DataStartOffset != 0)
			{
				break;
			}
			UE_LOGF(LogAudio, Error, "Failed to parse wave format header. A chunk header is truncated.");
			return false;
		}

		// Offset the byte index by the sizeof chunk header
		CurrByte += sizeof(FChunkHeader);

		// Now read which type of chunk this is and get the header info
		switch (ChunkHeader.ChunkId)
		{
			case CHUNK_ID_FMT:
			{
				OutHeader.FmtChunkHeader = ChunkHeader;

				if (!ReadChunkData(InSrcBufferData, InSrcBufferDataSize, CurrByte, ChunkHeader.ChunkDataSize, sizeof(FFormatChunk), &OutHeader.FmtChunk, TEXT("fmt ")))
				{
					return false;
				}
			}
			break;

			case CHUNK_ID_FACT:
			{
				OutHeader.FactChunkHeader = ChunkHeader;

				if (!ReadChunkData(InSrcBufferData, InSrcBufferDataSize, CurrByte, ChunkHeader.ChunkDataSize, sizeof(FFactChunk), &OutHeader.FactChunk, TEXT("fact")))
				{
					return false;
				}
			}
			break;

			case CHUNK_ID_DATA:
			{
				OutHeader.DataChunkHeader = ChunkHeader;

				// This is where bit-stream data starts in the AT9 file
				OutHeader.DataStartOffset = CurrByte;
			}
			break;

			case CHUNK_ID_SMPL:
			{
				OutHeader.SampleChunkHeader = ChunkHeader;

				const uint32 SampleChunkSize = sizeof(FSampleChunk) - sizeof(FSampleLoop) * STREAM_LOOPINFO_MAX;
				if (!ReadChunkData(InSrcBufferData, InSrcBufferDataSize, CurrByte, ChunkHeader.ChunkDataSize, SampleChunkSize, &OutHeader.SampleChunk, TEXT("smpl")))
				{
					return false;
				}

				// The loops follow the fixed part, and only the first STREAM_LOOPINFO_MAX are kept
				const uint32 LoopsReadSize = sizeof(FSampleLoop) * FMath::Min<uint32>(OutHeader.SampleChunk.SampleLoops, STREAM_LOOPINFO_MAX);
				if (!ReadChunkData(InSrcBufferData, InSrcBufferDataSize, CurrByte, ChunkHeader.ChunkDataSize, SampleChunkSize + LoopsReadSize, &OutHeader.SampleChunk, TEXT("smpl")))
				{
					return false;
				}
			}
			break;

			default:
			{
				UE_LOGF(LogAudio, Warning, "Wave file contained unknown RIFF chunk type (%d)", ChunkHeader.ChunkId);
			}
			break;

		}

		if (ChunkHeader.ChunkDataSize > InSrcBufferDataSize - CurrByte)
		{
			// Streamed audio is handed over with only the start of its data.
			if (ChunkHeader.ChunkId == CHUNK_ID_DATA)
			{
				break;
			}
			UE_LOGF(LogAudio, Error, "Failed to parse wave format header. A chunk is larger than the remaining %u bytes.", InSrcBufferDataSize - CurrByte);
			return false;
		}
		CurrByte += ChunkHeader.ChunkDataSize;

		// An odd-sized chunk is followed by a pad byte its size doesn't count. Some writers leave the pad out, so only a
		// zero byte is skipped; a chunk ID never starts with one.
		if ((ChunkHeader.ChunkDataSize & 1) != 0 && CurrByte < InSrcBufferDataSize && InSrcBufferData[CurrByte] == 0)
		{
			++CurrByte;
		}
	}

	return true;
}
