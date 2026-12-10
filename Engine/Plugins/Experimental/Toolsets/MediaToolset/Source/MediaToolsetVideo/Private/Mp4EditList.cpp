// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MediaToolsetVideo/Mp4EditList.h"

#include "Containers/UnrealString.h"
#include "CoreTypes.h"
#include "HAL/FileManager.h"
#include "Math/NumericLimits.h"
#include "Serialization/Archive.h"
#include "Templates/UniquePtr.h"

namespace UE::MediaToolsetVideo
{
	namespace
	{
		constexpr uint32 MakeBoxType(char A, char B, char C, char D)
		{
			return (static_cast<uint32>(static_cast<uint8>(A)) << 24)
				| (static_cast<uint32>(static_cast<uint8>(B)) << 16)
				| (static_cast<uint32>(static_cast<uint8>(C)) << 8)
				| static_cast<uint32>(static_cast<uint8>(D));
		}

		constexpr uint32 BoxMoov = MakeBoxType('m', 'o', 'o', 'v');
		constexpr uint32 BoxTrak = MakeBoxType('t', 'r', 'a', 'k');
		constexpr uint32 BoxMdia = MakeBoxType('m', 'd', 'i', 'a');
		constexpr uint32 BoxMdhd = MakeBoxType('m', 'd', 'h', 'd');
		constexpr uint32 BoxHdlr = MakeBoxType('h', 'd', 'l', 'r');
		constexpr uint32 BoxEdts = MakeBoxType('e', 'd', 't', 's');
		constexpr uint32 BoxElst = MakeBoxType('e', 'l', 's', 't');
		constexpr uint32 HandlerVideo = MakeBoxType('v', 'i', 'd', 'e');

		uint32 ReadBigEndian32(const uint8* Bytes)
		{
			return (static_cast<uint32>(Bytes[0]) << 24) | (static_cast<uint32>(Bytes[1]) << 16)
				| (static_cast<uint32>(Bytes[2]) << 8) | static_cast<uint32>(Bytes[3]);
		}

		uint64 ReadBigEndian64(const uint8* Bytes)
		{
			return (static_cast<uint64>(ReadBigEndian32(Bytes)) << 32)
				| static_cast<uint64>(ReadBigEndian32(Bytes + 4));
		}

		struct FBoxRange
		{
			int64 PayloadStart = 0;
			int64 PayloadEnd = 0;
		};

		bool ReadBytesAt(FArchive& Archive, int64 Position, uint8* Buffer, int64 Count)
		{
			if (Position < 0 || Count < 0 || Position + Count > Archive.TotalSize())
			{
				return false;
			}
			Archive.Seek(Position);
			Archive.Serialize(Buffer, Count);
			return !Archive.IsError();
		}

		/** BoxEnd is where the containing box stops, so a size running past it is rejected rather than read into a sibling's bytes. */
		bool ReadBoxHeader(FArchive& Archive, int64 Position, int64 BoxEnd, uint32& OutType, FBoxRange& OutPayload)
		{
			uint8 Header[16];
			if (BoxEnd - Position < 8 || !ReadBytesAt(Archive, Position, Header, 8))
			{
				return false;
			}

			uint64 Size = ReadBigEndian32(Header);
			OutType = ReadBigEndian32(Header + 4);
			int64 HeaderBytes = 8;
			if (Size == 1)
			{
				if (BoxEnd - Position < 16 || !ReadBytesAt(Archive, Position + 8, Header + 8, 8))
				{
					return false;
				}
				Size = ReadBigEndian64(Header + 8);
				HeaderBytes = 16;
			}
			else if (Size == 0)
			{
				// Runs to the end of its container, which is only legal for the last box.
				Size = static_cast<uint64>(BoxEnd - Position);
			}

			if (Size < static_cast<uint64>(HeaderBytes) || Size > static_cast<uint64>(BoxEnd - Position))
			{
				return false;
			}
			OutPayload.PayloadStart = Position + HeaderBytes;
			OutPayload.PayloadEnd = Position + static_cast<int64>(Size);
			return true;
		}

		bool FindChildBox(FArchive& Archive, FBoxRange Parent, uint32 WantedType, FBoxRange& OutPayload)
		{
			int64 Position = Parent.PayloadStart;
			while (Position < Parent.PayloadEnd)
			{
				uint32 Type = 0;
				FBoxRange Payload;
				if (!ReadBoxHeader(Archive, Position, Parent.PayloadEnd, Type, Payload))
				{
					return false;
				}
				if (Type == WantedType)
				{
					OutPayload = Payload;
					return true;
				}
				Position = Payload.PayloadEnd;
			}
			return false;
		}

		bool ReadFullBoxVersion(FArchive& Archive, FBoxRange Box, uint8& OutVersion)
		{
			uint8 Bytes[4];
			if (Box.PayloadEnd - Box.PayloadStart < 4 || !ReadBytesAt(Archive, Box.PayloadStart, Bytes, 4))
			{
				return false;
			}
			OutVersion = Bytes[0];
			return true;
		}

		/** Ticks per second of the track's own timeline, which is what elst counts in. */
		uint32 ReadMediaTimescale(FArchive& Archive, FBoxRange Mdhd)
		{
			uint8 Version = 0;
			if (!ReadFullBoxVersion(Archive, Mdhd, Version))
			{
				return 0;
			}
			// Creation and modification times precede it, and widen from 32 to 64 bits at v1.
			const int64 TimescaleOffset = Mdhd.PayloadStart + 4 + (Version == 1 ? 16 : 8);
			uint8 Bytes[4];
			if (Mdhd.PayloadEnd - TimescaleOffset < 4 || !ReadBytesAt(Archive, TimescaleOffset, Bytes, 4))
			{
				return 0;
			}
			return ReadBigEndian32(Bytes);
		}

		bool IsVideoHandler(FArchive& Archive, FBoxRange Hdlr)
		{
			// Version, flags and a pre_defined word precede the handler type.
			const int64 HandlerOffset = Hdlr.PayloadStart + 8;
			uint8 Bytes[4];
			if (Hdlr.PayloadEnd - HandlerOffset < 4 || !ReadBytesAt(Archive, HandlerOffset, Bytes, 4))
			{
				return false;
			}
			return ReadBigEndian32(Bytes) == HandlerVideo;
		}

		bool ReadFirstMediaEditTime(FArchive& Archive, FBoxRange Elst, int64& OutMediaTime)
		{
			uint8 Version = 0;
			if (!ReadFullBoxVersion(Archive, Elst, Version))
			{
				return false;
			}
			const int64 CountOffset = Elst.PayloadStart + 4;
			uint8 CountBytes[4];
			if (Elst.PayloadEnd - CountOffset < 4 || !ReadBytesAt(Archive, CountOffset, CountBytes, 4))
			{
				return false;
			}

			const uint32 EntryCount = ReadBigEndian32(CountBytes);
			const int64 EntryBytes = Version == 1 ? 20 : 12;
			int64 Position = CountOffset + 4;
			for (uint32 Index = 0; Index < EntryCount; ++Index)
			{
				uint8 Entry[20];
				if (Elst.PayloadEnd - Position < EntryBytes || !ReadBytesAt(Archive, Position, Entry, EntryBytes))
				{
					return false;
				}

				// A media_time of -1 is an empty edit: presentation time with no media behind
				// it, so it offsets nothing.
				const int64 MediaTime = Version == 1
					? static_cast<int64>(ReadBigEndian64(Entry + 8))
					: static_cast<int64>(static_cast<int32>(ReadBigEndian32(Entry + 4)));
				if (MediaTime >= 0)
				{
					OutMediaTime = MediaTime;
					return true;
				}
				Position += EntryBytes;
			}
			return false;
		}
	}

	double ReadMp4VideoPresentationOffsetSeconds(const FString& FilesystemPath)
	{
		TUniquePtr<FArchive> Archive(IFileManager::Get().CreateFileReader(*FilesystemPath));
		if (!Archive)
		{
			return 0.0;
		}

		const FBoxRange FileRange{0, Archive->TotalSize()};
		FBoxRange Moov;
		if (!FindChildBox(*Archive, FileRange, BoxMoov, Moov))
		{
			return 0.0;
		}

		int64 Position = Moov.PayloadStart;
		while (Position < Moov.PayloadEnd)
		{
			uint32 Type = 0;
			FBoxRange Trak;
			if (!ReadBoxHeader(*Archive, Position, Moov.PayloadEnd, Type, Trak))
			{
				return 0.0;
			}
			Position = Trak.PayloadEnd;

			FBoxRange Mdia;
			FBoxRange Hdlr;
			if (Type != BoxTrak
				|| !FindChildBox(*Archive, Trak, BoxMdia, Mdia)
				|| !FindChildBox(*Archive, Mdia, BoxHdlr, Hdlr)
				|| !IsVideoHandler(*Archive, Hdlr))
			{
				continue;
			}

			FBoxRange Edts;
			FBoxRange Elst;
			FBoxRange Mdhd;
			if (!FindChildBox(*Archive, Trak, BoxEdts, Edts)
				|| !FindChildBox(*Archive, Edts, BoxElst, Elst)
				|| !FindChildBox(*Archive, Mdia, BoxMdhd, Mdhd))
			{
				return 0.0;
			}

			const uint32 Timescale = ReadMediaTimescale(*Archive, Mdhd);
			int64 MediaTime = 0;
			if (Timescale == 0 || !ReadFirstMediaEditTime(*Archive, Elst, MediaTime))
			{
				return 0.0;
			}
			// Both values come from the file, and the reader converts this to ticks, where a
			// product beyond the integer domain is undefined rather than merely wrong.
			const double OffsetSeconds = static_cast<double>(MediaTime) / static_cast<double>(Timescale);
			return OffsetSeconds < static_cast<double>(MAX_int64) / 10000000.0 ? OffsetSeconds : 0.0;
		}
		return 0.0;
	}
}
