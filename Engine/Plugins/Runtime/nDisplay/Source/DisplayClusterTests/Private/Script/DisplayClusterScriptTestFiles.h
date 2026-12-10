// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "HAL/FileManager.h"
#include "Misc/FileHelper.h"
#include "Misc/Guid.h"
#include "Misc/Paths.h"

/**
 * Files written by the DisplayCluster.Script.AssetIO and .Validation specs, in the automation transient directory.
 */
namespace DisplayClusterScriptTestFiles
{
	/** Buffer and regions of the file written by WriteTestMPCDIFile */
	inline const TCHAR* const MPCDIBufferId = TEXT("Buffer_0");
	inline const TCHAR* const MPCDIRegionIds[] = { TEXT("RegionA"), TEXT("RegionB") };

	/** A unique absolute path in the automation transient directory, e.g. ".../ScriptTest_Export_<guid>.ndisplay" */
	inline FString MakeTempFilePath(const FString& BaseName, const FString& Extension)
	{
		const FString FileName = FString::Printf(TEXT("ScriptTest_%s_%s.%s"), *BaseName, *FGuid::NewGuid().ToString(EGuidFormats::Digits), *Extension);
		FString FullPath = FPaths::ConvertRelativePathToFull(FPaths::Combine(FPaths::AutomationTransientDir(), FileName));
		FPaths::NormalizeFilename(FullPath);
		return FullPath;
	}

	/** CRC-32 as used by zip archives (polynomial 0xEDB88320) */
	inline uint32 ZipCrc32(const TArray<uint8>& Data)
	{
		uint32 Crc = 0xFFFFFFFFu;
		for (const uint8 Byte : Data)
		{
			Crc ^= Byte;
			for (int32 Bit = 0; Bit < 8; ++Bit)
			{
				Crc = (Crc >> 1) ^ (0xEDB88320u & (0u - (Crc & 1u)));
			}
		}
		return ~Crc;
	}

	inline void AppendLittleEndian16(TArray<uint8>& Out, uint32 Value)
	{
		Out.Add(static_cast<uint8>(Value & 0xFF));
		Out.Add(static_cast<uint8>((Value >> 8) & 0xFF));
	}

	inline void AppendLittleEndian32(TArray<uint8>& Out, uint32 Value)
	{
		AppendLittleEndian16(Out, Value & 0xFFFF);
		AppendLittleEndian16(Out, (Value >> 16) & 0xFFFF);
	}

	/** A zip archive with uncompressed (stored) entries. Entry names are ASCII. */
	inline TArray<uint8> MakeStoredZip(const TArray<TPair<FString, TArray<uint8>>>& Entries)
	{
		// DOS date 1980-01-01, time 00:00
		constexpr uint32 DosDate = (1 << 5) | 1;

		TArray<uint8> Archive;
		TArray<uint8> CentralDirectory;

		for (const TPair<FString, TArray<uint8>>& Entry : Entries)
		{
			const FTCHARToUTF8 EntryName(*Entry.Key);
			const uint32 NameLength = static_cast<uint32>(EntryName.Length());
			const uint32 Size = static_cast<uint32>(Entry.Value.Num());
			const uint32 Crc = ZipCrc32(Entry.Value);
			const uint32 LocalHeaderOffset = static_cast<uint32>(Archive.Num());

			// Local file header
			AppendLittleEndian32(Archive, 0x04034b50);
			AppendLittleEndian16(Archive, 20);	// version needed
			AppendLittleEndian16(Archive, 0);	// flags
			AppendLittleEndian16(Archive, 0);	// method: stored
			AppendLittleEndian16(Archive, 0);	// time
			AppendLittleEndian16(Archive, DosDate);
			AppendLittleEndian32(Archive, Crc);
			AppendLittleEndian32(Archive, Size);	// compressed size
			AppendLittleEndian32(Archive, Size);	// uncompressed size
			AppendLittleEndian16(Archive, NameLength);
			AppendLittleEndian16(Archive, 0);	// extra length
			Archive.Append(reinterpret_cast<const uint8*>(EntryName.Get()), EntryName.Length());
			Archive.Append(Entry.Value);

			// Central directory header
			AppendLittleEndian32(CentralDirectory, 0x02014b50);
			AppendLittleEndian16(CentralDirectory, 20);	// version made by
			AppendLittleEndian16(CentralDirectory, 20);	// version needed
			AppendLittleEndian16(CentralDirectory, 0);	// flags
			AppendLittleEndian16(CentralDirectory, 0);	// method: stored
			AppendLittleEndian16(CentralDirectory, 0);	// time
			AppendLittleEndian16(CentralDirectory, DosDate);
			AppendLittleEndian32(CentralDirectory, Crc);
			AppendLittleEndian32(CentralDirectory, Size);
			AppendLittleEndian32(CentralDirectory, Size);
			AppendLittleEndian16(CentralDirectory, NameLength);
			AppendLittleEndian16(CentralDirectory, 0);	// extra length
			AppendLittleEndian16(CentralDirectory, 0);	// comment length
			AppendLittleEndian16(CentralDirectory, 0);	// disk number
			AppendLittleEndian16(CentralDirectory, 0);	// internal attributes
			AppendLittleEndian32(CentralDirectory, 0);	// external attributes
			AppendLittleEndian32(CentralDirectory, LocalHeaderOffset);
			CentralDirectory.Append(reinterpret_cast<const uint8*>(EntryName.Get()), EntryName.Length());
		}

		const uint32 CentralDirectoryOffset = static_cast<uint32>(Archive.Num());
		Archive.Append(CentralDirectory);

		// End of central directory
		AppendLittleEndian32(Archive, 0x06054b50);
		AppendLittleEndian16(Archive, 0);	// disk number
		AppendLittleEndian16(Archive, 0);	// disk with the central directory
		AppendLittleEndian16(Archive, static_cast<uint32>(Entries.Num()));
		AppendLittleEndian16(Archive, static_cast<uint32>(Entries.Num()));
		AppendLittleEndian32(Archive, static_cast<uint32>(CentralDirectory.Num()));
		AppendLittleEndian32(Archive, CentralDirectoryOffset);
		AppendLittleEndian16(Archive, 0);	// comment length

		return Archive;
	}

	/**
	 * Writes a minimal MPCDI 1.0 file (profile 3d): buffer Buffer_0 (1920x1080) with regions RegionA (left half) and
	 * RegionB (right half), each 960x1080 pixels with a frustum. It has no warp files, so it is enough for reading the
	 * structure and importing, not for rendering. Returns the absolute path, or an empty string if it couldn't be written.
	 */
	inline FString WriteTestMPCDIFile(const FString& BaseName)
	{
		const FString MPCDIXml = FString::Printf(TEXT(
			"<?xml version=\"1.0\" encoding=\"utf-8\"?>\n"
			"<MPCDI profile=\"3d\" geometry=\"1\" version=\"1.0\" date=\"2026-11-23 00:00:00\" level=\"1\">\n"
			"  <display>\n"
			"    <buffer id=\"%s\" Xresolution=\"1920\" Yresolution=\"1080\">\n"
			"      <region id=\"%s\" Xresolution=\"960\" Yresolution=\"1080\" x=\"0.0\" y=\"0.0\" xsize=\"0.5\" ysize=\"1.0\">\n"
			"        <frustum><yaw>-30</yaw><pitch>0</pitch><roll>0</roll><rightAngle>30</rightAngle><leftAngle>-30</leftAngle><upAngle>20</upAngle><downAngle>-20</downAngle></frustum>\n"
			"      </region>\n"
			"      <region id=\"%s\" Xresolution=\"960\" Yresolution=\"1080\" x=\"0.5\" y=\"0.0\" xsize=\"0.5\" ysize=\"1.0\">\n"
			"        <frustum><yaw>30</yaw><pitch>0</pitch><roll>0</roll><rightAngle>30</rightAngle><leftAngle>-30</leftAngle><upAngle>20</upAngle><downAngle>-20</downAngle></frustum>\n"
			"      </region>\n"
			"    </buffer>\n"
			"  </display>\n"
			"  <files>\n"
			"  </files>\n"
			"</MPCDI>\n"),
			MPCDIBufferId, MPCDIRegionIds[0], MPCDIRegionIds[1]);

		const FTCHARToUTF8 XmlUtf8(*MPCDIXml);
		TArray<uint8> XmlBytes;
		XmlBytes.Append(reinterpret_cast<const uint8*>(XmlUtf8.Get()), XmlUtf8.Length());

		TArray<TPair<FString, TArray<uint8>>> Entries;
		Entries.Emplace(TEXT("mpcdi.xml"), MoveTemp(XmlBytes));

		const FString FilePath = MakeTempFilePath(BaseName, TEXT("mpcdi"));
		return FFileHelper::SaveArrayToFile(MakeStoredZip(Entries), *FilePath) ? FilePath : FString();
	}

	/** Writes a text file (e.g. a corrupt .mpcdi or .ndisplay). Returns the absolute path, or an empty string if it couldn't be written. */
	inline FString WriteTestTextFile(const FString& BaseName, const FString& Extension, const FString& Text)
	{
		const FString FilePath = MakeTempFilePath(BaseName, Extension);
		return FFileHelper::SaveStringToFile(Text, *FilePath) ? FilePath : FString();
	}

	/** Deletes the files and clears the list */
	inline void DeleteTestFiles(TArray<FString>& InOutFilePaths)
	{
		for (const FString& FilePath : InOutFilePaths)
		{
			IFileManager::Get().Delete(*FilePath, false, false, true);
		}
		InOutFilePaths.Reset();
	}
}

#endif
