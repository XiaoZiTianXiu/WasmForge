// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "C2pa/Format/FileFormatUtilsC2PA.h"

#if WITH_C2PA

#include "C2pa/C2paFFI.h"
#include "C2pa/Context/C2paErrorUtils.h"
#include "Containers/ArrayView.h"
#include "Containers/StringConv.h"
#include "HAL/IConsoleManager.h"
#include "LogProvenanceC2PA.h"
#include "Misc/ScopeExit.h"
#include "ProvenanceC2PAModule.h"

namespace UE::ProvenanceC2PA::FileFormatDetail
{
constexpr int32 MaxExtensions = 2;

struct FKnownFormat
{
	const TCHAR* MimeType;

	/** Unused slots are nullptr. */
	const TCHAR* Extensions[MaxExtensions];
};

/**
 * The library reports formats as a flat list without pairing extensions to MIME types, so the pairs are listed here.
 * Formats missing from this table are not reported, even if the library supports them.
 */
constexpr FKnownFormat KnownFormats[] =
{
	{ TEXT("image/jpeg"), { TEXT("jpg"), TEXT("jpeg") } },
	{ TEXT("image/png"), { TEXT("png") } },
	{ TEXT("image/webp"), { TEXT("webp") } },
	{ TEXT("image/gif"), { TEXT("gif") } },
	{ TEXT("image/avif"), { TEXT("avif") } },
	{ TEXT("image/heic"), { TEXT("heic") } },
	{ TEXT("image/heif"), { TEXT("heif") } },
	{ TEXT("image/jxl"), { TEXT("jxl") } },
	{ TEXT("image/tiff"), { TEXT("tif"), TEXT("tiff") } },
	{ TEXT("image/x-adobe-dng"), { TEXT("dng") } },
	{ TEXT("image/x-sony-arw"), { TEXT("arw") } },
	{ TEXT("image/x-nikon-nef"), { TEXT("nef") } },
	{ TEXT("image/svg+xml"), { TEXT("svg") } },
	{ TEXT("video/mp4"), { TEXT("mp4") } },
	{ TEXT("video/quicktime"), { TEXT("mov") } },
	{ TEXT("video/x-m4v"), { TEXT("m4v") } },
	{ TEXT("video/x-msvideo"), { TEXT("avi") } },
	{ TEXT("audio/mp4"), { TEXT("m4a") } },
	{ TEXT("audio/mpeg"), { TEXT("mp3") } },
	{ TEXT("audio/wav"), { TEXT("wav") } },
	{ TEXT("audio/flac"), { TEXT("flac") } },
	{ TEXT("application/pdf"), { TEXT("pdf") } },
};

/** @return The entries of KnownFormats whose MIME type InLibraryFormats lists, keeping only the extensions it also lists. */
static TArray<AssetProvenance::FFileFormat> FilterKnownFormats(const TArray<FString>& InLibraryFormats)
{
	TArray<AssetProvenance::FFileFormat> Formats;
	for (const FKnownFormat& KnownFormat : KnownFormats)
	{
		if (!InLibraryFormats.Contains(KnownFormat.MimeType))
		{
			continue;
		}

		AssetProvenance::FFileFormat& Format = Formats.Add_GetRef({ .MimeType = KnownFormat.MimeType });
		for (const TCHAR* Extension : KnownFormat.Extensions)
		{
			if (Extension && InLibraryFormats.Contains(Extension))
			{
				Format.Extensions.Add(Extension);
			}
		}
	}

	return Formats;
}

static void LogFormats(const TCHAR* InHeading, const TArray<AssetProvenance::FFileFormat>& InFormats)
{
	UE_LOGF(LogProvenanceC2PA, Display, "%ls:", InHeading);
	for (const AssetProvenance::FFileFormat& Format : InFormats)
	{
		UE_LOGF(LogProvenanceC2PA, Display, "  %ls: %ls", *Format.MimeType, *FString::Join(Format.Extensions, TEXT(", ")));
	}
}

static void PrintSupportedFormats()
{
	// Registered whether or not the library loaded, so it must not reach the library when it did not.
	if (!FProvenanceC2PAModule::IsLibraryAvailable())
	{
		UE_LOGF(LogProvenanceC2PA, Warning, "The C2PA library is not loaded; content credentials are unavailable.");
		return;
	}

	LogFormats(TEXT("Reading embedded provenance data"), FileFormatUtils::GetReadableFormats());
	LogFormats(TEXT("Embedding provenance data"), FileFormatUtils::GetEmbeddableFormats());
}

static FAutoConsoleCommand PrintSupportedFormatsCommand(
	TEXT("c2pa.PrintSupportedFormats"),
	TEXT("Prints the file formats C2PA provenance data can be read from and embedded into."),
	FConsoleCommandDelegate::CreateStatic(&PrintSupportedFormats)
	);
}

namespace UE::ProvenanceC2PA::FileFormatUtils
{
TArray<AssetProvenance::FFileFormat> GetReadableFormats()
{
	// Wrapped in lambdas rather than passed by address: on Linux the address binds when the module loads, before
	// libc2pa_c.so is there, and the module fails to load. See ProvenanceC2PA.Build.cs.
	const TArray<FString> LibraryFormats = ReadLibraryFormats([](uintptr_t* OutCount) { return C2paFFI::c2pa_reader_supported_mime_types(OutCount); });
	return FileFormatDetail::FilterKnownFormats(LibraryFormats);
}

TArray<AssetProvenance::FFileFormat> GetEmbeddableFormats()
{
	const TArray<FString> LibraryFormats = ReadLibraryFormats([](uintptr_t* OutCount) { return C2paFFI::c2pa_builder_supported_mime_types(OutCount); });
	return FileFormatDetail::FilterKnownFormats(LibraryFormats);
}

TArray<FString> ReadLibraryFormats(const char* const* (*InQuery)(uintptr_t*))
{
	uintptr_t Count = 0;
	const char* const* const LibraryFormats = InQuery(&Count);
	if (!LibraryFormats)
	{
		UE_LOGF(LogProvenanceC2PA, Warning, "Could not read the formats the C2PA library handles. %ls", *C2paErrorUtils::ConsumeLastError());
		return {};
	}
	ON_SCOPE_EXIT { C2paFFI::c2pa_free_string_array(LibraryFormats, Count); };

	TArray<FString> Formats;
	for (const char* const LibraryFormat : TConstArrayView<const char*>(LibraryFormats, static_cast<int32>(Count)))
	{
		if (LibraryFormat)
		{
			Formats.Emplace(UTF8_TO_TCHAR(LibraryFormat));
		}
	}

	return Formats;
}
}

#endif // WITH_C2PA
