// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Provenance/Thumbnail/AssetThumbnailImage.h"

#include "ImageCore.h"
#include "ImageUtils.h"
#include "LogAssetProvenance.h"
#include "Memory/MemoryView.h"
#include "Misc/ObjectThumbnail.h"
#include "Misc/ObjectThumbnail.inl"
#include "ObjectTools.h"
#include "Provenance/Interface/Write/IManifestBuilder.h"
#include "Provenance/Settings/ProvenanceSettings.h"
#include "Templates/UnrealTemplate.h"
#include "UObject/NameTypes.h"
#include "UObject/Object.h"

namespace UE::AssetProvenance::ThumbnailImageDetail
{
/**
 * @param OutLoadedThumbnails Owns whatever had to be read off disk, so it has to outlive the return value.
 * @return The thumbnail Unreal holds for InAsset, or null if it holds none. Renders nothing.
 */
static const FObjectThumbnail* FindCachedThumbnail(UObject& InAsset, FThumbnailMap& OutLoadedThumbnails)
{
	// The package in memory first: an asset edited since it was loaded has its current thumbnail there and the one it
	// was last saved with on disk.
	if (const FObjectThumbnail* const InMemory = ThumbnailTools::GetThumbnailForObject(&InAsset))
	{
		return InMemory;
	}

	const FName FullName(*InAsset.GetFullName());
	if (!ThumbnailTools::ConditionallyLoadThumbnailsForObjects({ FullName }, OutLoadedThumbnails))
	{
		return nullptr;
	}

	return OutLoadedThumbnails.Find(FullName);
}

/** How a chosen format is named to the encoder and to whoever reads the manifest, and what to encode it at. */
struct FImageFormatChoice
{
	/** As FImageUtils names formats, which is by file extension. */
	const TCHAR* Extension;

	const TCHAR* MimeType;

	/** Read only for JPEG. Zero asks each format for its own default. */
	int32 Quality;
};

/** JPEG cannot carry an alpha channel, and PNG costs several times as many bytes for a thumbnail with nothing to keep. */
static FImageFormatChoice ChooseImageFormat(const FImageView& InImage)
{
	constexpr int32 JpegQuality = 90;
	constexpr int32 FormatDefaultQuality = 0;

	const TArrayView64<FColor> Pixels = InImage.AsBGRA8();
	const bool bHasTransparency = Pixels.ContainsByPredicate([](const FColor& InPixel) { return InPixel.A != MAX_uint8; });
	return bHasTransparency
		? FImageFormatChoice{ TEXT("png"), TEXT("image/png"), FormatDefaultQuality }
		: FImageFormatChoice{ TEXT("jpg"), TEXT("image/jpeg"), JpegQuality };
}
}

namespace UE::AssetProvenance
{
TValueOrError<FEncodedThumbnail, FRecordThumbnailError> EncodeCachedThumbnail(UObject& InAsset)
{
	FThumbnailMap LoadedThumbnails;
	const FObjectThumbnail* const Thumbnail = ThumbnailImageDetail::FindCachedThumbnail(InAsset, LoadedThumbnails);
	if (!Thumbnail || !Thumbnail->HasValidImageData())
	{
		return MakeError<FRecordThumbnailError>(ERecordThumbnailErrorCode::NoThumbnail);
	}

	// Encoded from the pixels rather than handed on as the bytes the package already stores: Unreal's thumbnail
	// compressors give BGRA to the image wrappers as if it were RGBA, so what a package stores has its red and blue
	// channels swapped. Unreal is both writer and reader of those bytes so it never notices, and anything that opens a
	// manifest would.
	const FImageView Image = Thumbnail->GetImage();
	const ThumbnailImageDetail::FImageFormatChoice Format = ThumbnailImageDetail::ChooseImageFormat(Image);

	FEncodedThumbnail Encoded;
	if (!FImageUtils::CompressImage(Encoded.Bytes, Format.Extension, Image, Format.Quality))
	{
		UE_LOGF(LogAssetProvenance, Warning, "'%ls' has a %dx%d thumbnail, but it could not be encoded as %ls.",
			*InAsset.GetPathName(), Image.SizeX, Image.SizeY, Format.Extension);
		return MakeError<FRecordThumbnailError>(ERecordThumbnailErrorCode::GenericError);
	}

	const uint64 MaxSizeInBytes = GetDefault<UProvenanceSettings>()->Thumbnails.GetMaxSizeInBytes();
	if (static_cast<uint64>(Encoded.Bytes.Num()) > MaxSizeInBytes)
	{
		UE_LOGF(LogAssetProvenance, Warning, "The %dx%d thumbnail of '%ls' encodes to %" INT64_FMT " bytes as %ls, more than the %" UINT64_FMT " bytes a thumbnail may take, so it was not recorded.",
			Image.SizeX, Image.SizeY, *InAsset.GetPathName(), Encoded.Bytes.Num(), Format.Extension, MaxSizeInBytes
			);
		return MakeError<FRecordThumbnailError>(ERecordThumbnailErrorCode::TooLarge);
	}

	Encoded.MimeType = Format.MimeType;
	return MakeValue(MoveTemp(Encoded));
}

TValueOrError<void, FRecordThumbnailError> RecordThumbnailInto(UObject& InAsset, IManifestBuilder& InBuilder)
{
	const TValueOrError<FEncodedThumbnail, FRecordThumbnailError> Thumbnail = EncodeCachedThumbnail(InAsset);
	if (Thumbnail.HasError())
	{
		return MakeError<FRecordThumbnailError>(Thumbnail.GetError().ErrorCode);
	}

	const FEncodedThumbnail& Encoded = Thumbnail.GetValue();
	if (!InBuilder.SetThumbnail(MakeMemoryView(Encoded.Bytes), Encoded.MimeType))
	{
		return MakeError<FRecordThumbnailError>(ERecordThumbnailErrorCode::GenericError);
	}

	return MakeValue();
}
}
