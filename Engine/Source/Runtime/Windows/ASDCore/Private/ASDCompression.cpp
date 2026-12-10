// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ASDCompression.h"

#include "ASDCoreLog.h"

#include "Compression/OodleDataCompression.h"
#include "GenericPlatform/GenericPlatformFile.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformFileManager.h"
#include "HAL/PlatformTime.h"
#include "Math/UnrealMathUtility.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"

namespace ASDCore
{

//--------------------------------------------------------------------------------------------------
// File-local types and helpers
//--------------------------------------------------------------------------------------------------

struct FCompressedHeader
{
	uint32 Magic;
	uint32 Version;
	int64  UncompressedSize;
	int64  CompressedSize;
};

static constexpr uint32 ASDCompressedVersion = 1;

// Sanity ceiling on the allocation triggered by an attacker-controlled header field,
// AND a known operational limit. Current production SODB ~1.9 GB, PSDB ~1.2 GB (2026-05).
// Kraken-Optimal2 encode cost at >4 GB is unmeasured -- if you hit this cap, measure
// encode time at the new size on a representative artifact before bumping the constant.
static constexpr int64 MAX_UNCOMPRESSED_SIZE = 4LL * 1024 * 1024 * 1024;

// True if Magic matches any payload-type tag we know how to compress/decompress.
// Used to distinguish "raw file (unknown leading bytes)" from "ASD-compressed but with
// a different payload tag than the caller expected" -- the latter is a routing bug we
// want to surface loudly rather than silently no-op past.
static bool IsKnownASDMagic(uint32 Magic)
{
	return Magic == PSDBCompressedMagic || Magic == SODBCompressedMagic;
}

// Result of the cheap on-disk probe. We need three outcomes, not two: "compressed with
// expected magic" (proceed), "raw or unreadable file" (no-op), and "compressed but with
// a known-wrong magic" (hard error -- caller passed an SODB to a PSDB decompress or vice
// versa, indicating an upstream routing bug).
enum class EProbeResult : uint8
{
	NotCompressed,        // No header, short file, IO error, or unknown leading magic
	CompressedExpected,   // Leading magic matches ExpectedMagic
	CompressedWrongMagic, // Leading magic is a known ASD magic but not the expected one
};

// Cheap on-disk probe: reads only the leading magic field, not the whole file. Used by
// DecompressFileInPlace to short-circuit the no-op path before the GB-scale LoadFileToArray.
// `OutActualMagic` is populated only when the result is CompressedWrongMagic, for logging.
static EProbeResult ProbeCompressedFile(const FString& FilePath, uint32 ExpectedMagic, uint32& OutActualMagic)
{
	OutActualMagic = 0;

	IPlatformFile& PlatformFile = FPlatformFileManager::Get().GetPlatformFile();
	TUniquePtr<IFileHandle> Handle(PlatformFile.OpenRead(*FilePath));
	if (!Handle)
	{
		return EProbeResult::NotCompressed;
	}

	uint32 LeadingMagic = 0;
	if (!Handle->Read(reinterpret_cast<uint8*>(&LeadingMagic), sizeof(LeadingMagic)))
	{
		return EProbeResult::NotCompressed;
	}

	if (LeadingMagic == ExpectedMagic)
	{
		return EProbeResult::CompressedExpected;
	}
	if (IsKnownASDMagic(LeadingMagic))
	{
		OutActualMagic = LeadingMagic;
		return EProbeResult::CompressedWrongMagic;
	}
	return EProbeResult::NotCompressed;
}

// Format a 4-byte ASD magic as its source-code char tag (e.g. "PSDB") for diagnostics.
// Magics are constructed via byte-shift of ASCII chars, so this round-trips cleanly.
static FString FormatMagic(uint32 Magic)
{
	const TCHAR Chars[5] = {
		static_cast<TCHAR>((Magic >> 24) & 0xFF),
		static_cast<TCHAR>((Magic >> 16) & 0xFF),
		static_cast<TCHAR>((Magic >>  8) & 0xFF),
		static_cast<TCHAR>((Magic      ) & 0xFF),
		TCHAR('\0'),
	};
	return FString(Chars);
}

static bool CompressBufferImpl(
	TArrayView<const uint8> UncompressedBytes,
	uint32                  Magic,
	int64                   MinChunkSize,
	const TCHAR*            DiagnosticName,
	TArray64<uint8>&        OutCompressedFile)
{
	const int64 UncompressedSize     = UncompressedBytes.Num();
	const int64 CompressedBufferSize = FOodleDataCompression::CompressedBufferSizeNeeded(UncompressedSize);

	TArray64<uint8> CompressedData;
	CompressedData.SetNumUninitialized(CompressedBufferSize);

	const double CompressStart = FPlatformTime::Seconds();
	const int64 CompressedSize = FOodleDataCompression::CompressParallel(
		CompressedData.GetData(), CompressedBufferSize,
		UncompressedBytes.GetData(), UncompressedSize,
		FOodleDataCompression::ECompressor::Kraken,
		FOodleDataCompression::ECompressionLevel::Optimal2,
		false,             // CompressIndependentChunks=false: keep cross-chunk dictionary for best ratio
		MinChunkSize
	);

	if (CompressedSize <= 0)
	{
		UE_LOG(LogASDCore, Error, TEXT("Kraken compression failed for: %s"), DiagnosticName);
		return false;
	}

	FCompressedHeader Header;
	Header.Magic            = Magic;
	Header.Version          = ASDCompressedVersion;
	Header.UncompressedSize = UncompressedSize;
	Header.CompressedSize   = CompressedSize;

	OutCompressedFile.SetNumUninitialized(sizeof(FCompressedHeader) + CompressedSize);
	FMemory::Memcpy(OutCompressedFile.GetData(),                              &Header,                  sizeof(FCompressedHeader));
	FMemory::Memcpy(OutCompressedFile.GetData() + sizeof(FCompressedHeader),  CompressedData.GetData(), CompressedSize);

	const double CompressSeconds = FPlatformTime::Seconds() - CompressStart;
	const double Ratio           = (double)UncompressedSize / (double)CompressedSize;
	const double EncodeMBps      = (UncompressedSize / (1024.0 * 1024.0)) / FMath::Max(CompressSeconds, 0.001);
	UE_LOG(LogASDCore, Display, TEXT("  Compressed: %s (%.1f MB -> %.1f MB, %.1f:1, %.1fs, %.1f MB/s, chunk=%lld MB)"),
		DiagnosticName,
		UncompressedSize / (1024.0 * 1024.0),
		CompressedSize   / (1024.0 * 1024.0),
		Ratio, CompressSeconds, EncodeMBps,
		(long long)(MinChunkSize >> 20));

	return true;
}

static bool DecompressBufferImpl(
	TArrayView<const uint8> CompressedFile,
	uint32                  ExpectedMagic,
	const TCHAR*            DiagnosticName,
	TArray64<uint8>&        OutBytes)
{
	if (CompressedFile.Num() < (int64)sizeof(FCompressedHeader))
	{
		UE_LOG(LogASDCore, Error, TEXT("Compressed file too small: %s"), DiagnosticName);
		return false;
	}

	FCompressedHeader Header;
	FMemory::Memcpy(&Header, CompressedFile.GetData(), sizeof(Header));

	if (Header.Magic != ExpectedMagic)
	{
		UE_LOG(LogASDCore, Error, TEXT("Invalid compressed file magic in: %s"), DiagnosticName);
		return false;
	}

	if (Header.Version != ASDCompressedVersion)
	{
		UE_LOG(LogASDCore, Error, TEXT("Unsupported compressed file version %u (expected %u) in: %s"),
			Header.Version, ASDCompressedVersion, DiagnosticName);
		return false;
	}

	const uint8* CompressedData   = CompressedFile.GetData() + sizeof(FCompressedHeader);
	const int64  CompressedSize   = Header.CompressedSize;
	const int64  UncompressedSize = Header.UncompressedSize;

	// Subtraction form to avoid signed overflow in the equivalent addition.
	if (CompressedSize <= 0 || CompressedSize > CompressedFile.Num() - int64(sizeof(FCompressedHeader)))
	{
		UE_LOG(LogASDCore, Error, TEXT("Invalid compressed size in: %s"), DiagnosticName);
		return false;
	}

	if (UncompressedSize <= 0 || UncompressedSize > MAX_UNCOMPRESSED_SIZE)
	{
		UE_LOG(LogASDCore, Error, TEXT("Invalid uncompressed size (%lld) in: %s"), UncompressedSize, DiagnosticName);
		return false;
	}

	OutBytes.SetNumUninitialized(UncompressedSize);

	if (!FOodleDataCompression::Decompress(
		OutBytes.GetData(), UncompressedSize,
		CompressedData, CompressedSize))
	{
		UE_LOG(LogASDCore, Error, TEXT("Kraken decompression failed for: %s"), DiagnosticName);
		return false;
	}

	UE_LOG(LogASDCore, Display, TEXT("  Decompressed: %s (%.1f MB -> %.1f MB)"),
		DiagnosticName,
		CompressedSize   / (1024.0 * 1024.0),
		UncompressedSize / (1024.0 * 1024.0));

	return true;
}

/** Write Bytes to a sibling .compress.tmp then atomically replace FilePath. Original intact on
 *  in-process failure; see the Move() comment below for the crash-vs-power-loss caveats.
 *  Suffix is shared contract with GenerateSODB's -Clean cleanup -- keep them in sync. */
static bool ReplaceFileAtomically(const FString& FilePath, TArrayView<const uint8> Bytes, const TCHAR* DiagnosticName)
{
	const FString TempPath = FilePath + TEXT(".compress.tmp");
	if (!FFileHelper::SaveArrayToFile(MakeArrayView(Bytes.GetData(), Bytes.Num()), *TempPath))
	{
		UE_LOG(LogASDCore, Error, TEXT("Failed to write temp file for in-place replacement: %s (target: %s)"), *TempPath, DiagnosticName);
		IFileManager::Get().Delete(*TempPath, /*RequireExists=*/false, /*EvenReadOnly=*/false, /*Quiet=*/true);
		return false;
	}

	// IFileManager::Move on Windows = MoveFileEx with MOVEFILE_REPLACE_EXISTING. Atomic
	// replacement under normal operation when src and dst are on the same volume; NOT
	// crash-safe across power loss (no MOVEFILE_WRITE_THROUGH, no fsync). Build artifacts
	// are reproducible, so a torn rename means we re-run the step -- acceptable.
	//
	// EvenIfReadOnly=false is intentional. SODB/PSDB outputs live under Saved/ASD/ and
	// are never RO-marked by Perforce or by the build flows that consume them (Horde
	// agent workspaces, UBA, Wine). If a Move ever fails because the target is RO,
	// that means we're writing into a directory we shouldn't be -- surface the failure
	// rather than mask it by force-replacing.
	if (!IFileManager::Get().Move(*FilePath, *TempPath, /*Replace=*/true, /*EvenIfReadOnly=*/false, /*Attributes=*/false, /*bDoNotRetryOrError=*/false))
	{
		UE_LOG(LogASDCore, Error, TEXT("Failed to atomically replace file with temp: %s (target: %s)"), *TempPath, DiagnosticName);
		IFileManager::Get().Delete(*TempPath, /*RequireExists=*/false, /*EvenReadOnly=*/false, /*Quiet=*/true);
		return false;
	}
	return true;
}

//--------------------------------------------------------------------------------------------------
// Public API
//--------------------------------------------------------------------------------------------------

bool CompressFileInPlace(const FString& FilePath, uint32 Magic, int64 MinChunkSize)
{
	TArray64<uint8> UncompressedData;
	if (!FFileHelper::LoadFileToArray(UncompressedData, *FilePath))
	{
		UE_LOG(LogASDCore, Error, TEXT("Failed to read file for compression: %s"), *FilePath);
		return false;
	}

	const FString DiagnosticName = FPaths::GetCleanFilename(FilePath);

	TArray64<uint8> OutputData;
	if (!CompressBufferImpl(UncompressedData, Magic, MinChunkSize, *DiagnosticName, OutputData))
	{
		return false;
	}

	return ReplaceFileAtomically(FilePath, MakeArrayView(OutputData.GetData(), OutputData.Num()), *DiagnosticName);
}

bool DecompressFileInPlace(const FString& FilePath, uint32 ExpectedMagic)
{
	// Cheap header probe first: skip the GB-scale LoadFileToArray when the file is
	// already uncompressed. Callers (RegisterPSDBs, ReadSODBEntries, coordinator
	// EXE-direct guard) invoke this unconditionally on every run, so the no-op path
	// must not pay full IO cost.
	uint32 ActualMagic = 0;
	const EProbeResult Probe = ProbeCompressedFile(FilePath, ExpectedMagic, ActualMagic);
	if (Probe == EProbeResult::NotCompressed)
	{
		UE_LOG(LogASDCore, Verbose, TEXT("DecompressFileInPlace: no-op (already uncompressed): %s"), *FilePath);
		return true;
	}
	if (Probe == EProbeResult::CompressedWrongMagic)
	{
		// File is ASD-compressed but with a different payload tag than the caller asked for.
		// This is a routing bug somewhere upstream (e.g. PSDB landed in an SODB slot); silently
		// no-op'ing would let downstream readers crash on opaque bytes. Fail loudly here so
		// the offending caller surfaces in the log.
		UE_LOG(LogASDCore, Error,
			TEXT("DecompressFileInPlace: %s is ASD-compressed with magic '%s' but caller expected '%s' -- upstream routing bug"),
			*FilePath, *FormatMagic(ActualMagic), *FormatMagic(ExpectedMagic));
		return false;
	}

	TArray64<uint8> FileData;
	if (!FFileHelper::LoadFileToArray(FileData, *FilePath))
	{
		UE_LOG(LogASDCore, Error, TEXT("Failed to read file for in-place decompression: %s"), *FilePath);
		return false;
	}

	const FString DiagnosticName = FPaths::GetCleanFilename(FilePath);

	TArray64<uint8> UncompressedData;
	if (!DecompressBufferImpl(FileData, ExpectedMagic, *DiagnosticName, UncompressedData))
	{
		return false;
	}

	return ReplaceFileAtomically(FilePath, MakeArrayView(UncompressedData.GetData(), UncompressedData.Num()), *DiagnosticName);
}

} // namespace ASDCore
