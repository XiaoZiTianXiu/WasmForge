// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "HolePunch/UnrealCanvasPunchVideoRotation.h"

#include "GenericPlatform/GenericPlatformFile.h"
#include "HAL/PlatformFileManager.h"
#include "Misc/DateTime.h"
#include "Misc/Paths.h"

namespace UnrealCanvasPunchVideoRotationImpl
{
	/** Boxes walked at one level before giving up on a file. A real file has a handful. */
	constexpr int32 MaxBoxesPerLevel = 1024;

	/** The tkhd fields before the matrix: version and flags, then the times, id and duration (wider in version 1),
	 *  then reserved, layer, alternate group, volume and reserved. */
	constexpr int64 TkhdMatrixOffsetV0 = 4 + 20 + 16;
	constexpr int64 TkhdMatrixOffsetV1 = 4 + 32 + 16;

	/** The matrix's a, b, c, d entries, the first five 32-bit words without the middle u. */
	constexpr int64 TkhdMatrixReadBytes = 5 * 4;

	/** 16.16 fixed point. */
	constexpr double FixedOne = 65536.0;

	static uint32 ReadBE32(const uint8* P)
	{
		return (static_cast<uint32>(P[0]) << 24) | (static_cast<uint32>(P[1]) << 16) | (static_cast<uint32>(P[2]) << 8)
			| static_cast<uint32>(P[3]);
	}

	static uint64 ReadBE64(const uint8* P)
	{
		return (static_cast<uint64>(ReadBE32(P)) << 32) | ReadBE32(P + 4);
	}

	static constexpr uint32 FourCC(const char (&S)[5])
	{
		return (static_cast<uint32>(static_cast<uint8>(S[0])) << 24) | (static_cast<uint32>(static_cast<uint8>(S[1])) << 16)
			| (static_cast<uint32>(static_cast<uint8>(S[2])) << 8) | static_cast<uint32>(static_cast<uint8>(S[3]));
	}

	/** Box types are printable four-character codes; anything else is not ISO BMFF. */
	static bool IsPrintableType(const uint32 Type)
	{
		for (int32 Shift = 0; Shift < 32; Shift += 8)
		{
			const uint8 Char = static_cast<uint8>(Type >> Shift);
			if (Char < 0x20 || Char > 0x7E)
			{
				return false;
			}
		}
		return true;
	}

	struct FBoxSpan
	{
		uint32 Type = 0;
		int64 PayloadStart = 0;
		int64 End = 0;
	};

	/** Reads the box header at Offset, which must end by End. False at a header that does not fit or is not a box. */
	static bool ReadBox(IFileHandle& File, const int64 Offset, const int64 End, FBoxSpan& Out)
	{
		uint8 Header[16];
		if (Offset + 8 > End || !File.Seek(Offset) || !File.Read(Header, 8))
		{
			return false;
		}
		uint64 Size = ReadBE32(Header);
		Out.Type = ReadBE32(Header + 4);
		int64 HeaderBytes = 8;
		if (Size == 1)
		{
			if (Offset + 16 > End || !File.Read(Header + 8, 8))
			{
				return false;
			}
			Size = ReadBE64(Header + 8);
			HeaderBytes = 16;
		}
		else if (Size == 0)
		{
			Size = static_cast<uint64>(End - Offset);
		}
		if (!IsPrintableType(Out.Type) || Size < static_cast<uint64>(HeaderBytes) || Size > static_cast<uint64>(End - Offset))
		{
			return false;
		}
		Out.PayloadStart = Offset + HeaderBytes;
		Out.End = Offset + static_cast<int64>(Size);
		return true;
	}

	/** The first child of [Start, End) of type Type, reading box headers only. */
	static bool FindChild(IFileHandle& File, const int64 Start, const int64 End, const uint32 Type, FBoxSpan& Out)
	{
		int64 Offset = Start;
		for (int32 Count = 0; Count < MaxBoxesPerLevel && ReadBox(File, Offset, End, Out); ++Count)
		{
			if (Out.Type == Type)
			{
				return true;
			}
			Offset = Out.End;
		}
		return false;
	}

	/** Whether a trak's handler (mdia/hdlr: version and flags, pre_defined, then the handler type) is video. */
	static bool IsVideoTrak(IFileHandle& File, const FBoxSpan& Trak)
	{
		FBoxSpan Mdia, Hdlr;
		uint8 Payload[12];
		return FindChild(File, Trak.PayloadStart, Trak.End, FourCC("mdia"), Mdia)
			&& FindChild(File, Mdia.PayloadStart, Mdia.End, FourCC("hdlr"), Hdlr)
			&& Hdlr.End - Hdlr.PayloadStart >= static_cast<int64>(sizeof(Payload))
			&& File.Seek(Hdlr.PayloadStart) && File.Read(Payload, sizeof(Payload))
			&& ReadBE32(Payload + 8) == FourCC("vide");
	}

	/** Degrees counterclockwise from a tkhd's matrix, as ffmpeg's av_display_rotation_get reads it, normalized to
	 *  0..270. A mirrored matrix (negative determinant) is not a rotation: 0. */
	static int32 ReadTkhdDegrees(IFileHandle& File, const FBoxSpan& Tkhd)
	{
		uint8 Version = 0;
		if (!File.Seek(Tkhd.PayloadStart) || !File.Read(&Version, 1))
		{
			return 0;
		}
		const int64 MatrixOffset = Version == 1 ? TkhdMatrixOffsetV1 : TkhdMatrixOffsetV0;
		uint8 Matrix[TkhdMatrixReadBytes];
		if (Tkhd.End - Tkhd.PayloadStart < MatrixOffset + TkhdMatrixReadBytes
			|| !File.Seek(Tkhd.PayloadStart + MatrixOffset) || !File.Read(Matrix, TkhdMatrixReadBytes))
		{
			return 0;
		}
		const double A = static_cast<int32>(ReadBE32(Matrix)) / FixedOne;
		const double B = static_cast<int32>(ReadBE32(Matrix + 4)) / FixedOne;
		const double C = static_cast<int32>(ReadBE32(Matrix + 12)) / FixedOne;
		const double D = static_cast<int32>(ReadBE32(Matrix + 16)) / FixedOne;
		if ((A == 0.0 && B == 0.0) || A * D - B * C < 0.0)
		{
			return 0;
		}
		const int32 Quarter = FMath::RoundToInt(-FMath::RadiansToDegrees(FMath::Atan2(B, A)) / 90.0);
		return ((Quarter % 4 + 4) % 4) * 90;
	}

	static int32 ReadFromFile(const FString& Path)
	{
		const TUniquePtr<IFileHandle> File(FPlatformFileManager::Get().GetPlatformFile().OpenRead(*Path, /*bAllowWrite*/ true));
		if (!File.IsValid())
		{
			return 0;
		}
		const int64 FileSize = File->Size();
		FBoxSpan Moov;
		if (!FindChild(*File, 0, FileSize, FourCC("moov"), Moov))
		{
			return 0;
		}
		// The first video track carries the display matrix in its tkhd.
		int64 Offset = Moov.PayloadStart;
		FBoxSpan Box;
		for (int32 Count = 0; Count < MaxBoxesPerLevel && ReadBox(*File, Offset, Moov.End, Box); ++Count)
		{
			Offset = Box.End;
			if (Box.Type != FourCC("trak") || !IsVideoTrak(*File, Box))
			{
				continue;
			}
			FBoxSpan Tkhd;
			return FindChild(*File, Box.PayloadStart, Box.End, FourCC("tkhd"), Tkhd) ? ReadTkhdDegrees(*File, Tkhd) : 0;
		}
		return 0;
	}

	struct FCachedRotation
	{
		int64 Size = -1;
		FDateTime Modified;
		int32 Degrees = 0;
	};

	/** By path, for the file version it was read from. Game thread only. */
	static TMap<FString, FCachedRotation>& Cache()
	{
		static TMap<FString, FCachedRotation> Rotations;
		return Rotations;
	}
}

int32 UnrealCanvasPunchVideoRotation::ReadDegreesCCW(const FString& File)
{
	using namespace UnrealCanvasPunchVideoRotationImpl;

	// ISO BMFF the punch's players open. Matroska has no rotation in common use.
	const FString Extension = FPaths::GetExtension(File).ToLower();
	if (Extension != TEXT("mp4") && Extension != TEXT("mov") && Extension != TEXT("m4v"))
	{
		return 0;
	}
	const FFileStatData Stat = FPlatformFileManager::Get().GetPlatformFile().GetStatData(*File);
	if (!Stat.bIsValid || Stat.bIsDirectory)
	{
		return 0;
	}
	FCachedRotation& Cached = Cache().FindOrAdd(File);
	if (Cached.Size != Stat.FileSize || Cached.Modified != Stat.ModificationTime)
	{
		Cached.Size = Stat.FileSize;
		Cached.Modified = Stat.ModificationTime;
		Cached.Degrees = ReadFromFile(File);
	}
	return Cached.Degrees;
}
