// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ApvParser.h"
#include "ApvMediaLog.h"
#include "HAL/FileManager.h"

namespace UE::ApvMedia
{
	FApvBitReader::FApvBitReader(const FString& InFilename, FArchive* InArchive)
		: Filename(InFilename)
		, FileReader(InArchive)
	{
		if (!InArchive)
		{
			OwnedFileReader.Reset(IFileManager::Get().CreateFileReader(*InFilename));
			FileReader = OwnedFileReader.Get();
		}
	}

	FApvBitReader::~FApvBitReader()
	{
		if (OwnedFileReader)
		{
			OwnedFileReader->Close();
		}
	}

	bool FApvParser::ParseFrameInfo(FApvBitReader& InStream, const FApvAccessUnitHeader& InAccessUnitHeader, TArray<FApvParserFrameHeader>& OutFrameHeaders)
	{
		if (InStream.AtEnd() || !InStream.IsValid())
		{
			UE_LOGF(LogApvMedia, Error, "FApvParser::ParseFrameInfo: No more data to read.");
			return false;
		}

		// Calculate the end of the access unit.
		int64 AccessUnitEnd = InAccessUnitHeader.StartOffset + InAccessUnitHeader.Size;

		uint32 Signature = 0;

		if (AccessUnitEnd - InStream.Tell() < static_cast<int32>(sizeof(Signature)))
		{
			UE_LOGF(LogApvMedia, Error, "FApvParser::ParseFrameInfo: Not enough data to read signature.");
			return false;
		}

		InStream << Signature;

		if (Signature != Apv1Signature)
		{
			UE_LOGF(LogApvMedia, Error, "FApvParser::ParseFrameInfo: Unexpected access unit signature.");
			return false;
		}

		constexpr int32 SizeOfPbuSize = sizeof(int32);

		// Parse PBUs within this access unit.
		while (!InStream.AtEnd() && InStream.Tell() + SizeOfPbuSize < AccessUnitEnd)
		{
			int32 PbuSize = 0;
			InStream << PbuSize;

			const int64 PbuStartOffset = InStream.Tell();

			// The pbu header, and for a frame the fixed part of its header: frame_info, the color description and
			// quantization matrix flags and the tile info without tile sizes (155 bits, byte aligned).
			constexpr int32 PbuHeaderBytes = 4;
			constexpr int32 MinFrameHeaderBytes = 20;

			if (PbuSize < PbuHeaderBytes || (PbuSize + PbuStartOffset) > AccessUnitEnd)
			{
				UE_LOGF(LogApvMedia, Error, "FApvParser::ParseFrameInfo: Unexpected pbu size (%d).", PbuSize);
				return false;
			}

			// Pbu header
			FApvPbuHeader PbuHeader;
			PbuHeader.Read(InStream);

			// We only care about primary frame for now.
			if (PbuHeader.Type == OAPV_PBU_TYPE_PRIMARY_FRAME || PbuHeader.Type == OAPV_PBU_TYPE_NON_PRIMARY_FRAME)
			{
				if (PbuSize < PbuHeaderBytes + MinFrameHeaderBytes)
				{
					UE_LOGF(LogApvMedia, Error, "FApvParser::ParseFrameInfo: Frame pbu too small for a frame header (%d bytes).", PbuSize);
					return false;
				}

				FApvParserFrameHeader ParserFrameHeader;
				ParserFrameHeader.PbuStartOffset = PbuStartOffset;
				ParserFrameHeader.PbuSize = PbuSize;
				ParserFrameHeader.PbuType = PbuHeader.Type;
				ParserFrameHeader.GroupId = PbuHeader.GroupId;
				ParserFrameHeader.FrameHeader.Read(InStream, PbuStartOffset + PbuSize);

				// Tile indices are int32 downstream, and the decoder rejects larger grids too.
				const FApvFrameHeader& FrameHeader = ParserFrameHeader.FrameHeader;
				const FIntPoint NumTiles = FrameHeader.TileInfo.GetNumTiles(FrameHeader.FrameInfo);
				if (static_cast<int64>(NumTiles.X) * NumTiles.Y > MAX_int32)
				{
					UE_LOGF(LogApvMedia, Error, "FApvParser::ParseFrameInfo: Unsupported tile grid (%dx%d).", NumTiles.X, NumTiles.Y);
					return false;
				}
				OutFrameHeaders.Add(MoveTemp(ParserFrameHeader));
			}
			
			// Skip the remainder of the pbu.
			InStream.Seek(PbuStartOffset + PbuSize);
		}

		return !OutFrameHeaders.IsEmpty();
	}
}