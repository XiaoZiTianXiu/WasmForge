// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "GenericImgMediaReader.h"
#include "ImgMediaPrivate.h"

#include "ImageUtils.h"
#include "Loader/ImgMediaLoader.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"


bool FGenericImgMediaReader::IsSupportedFormat(const ERawImageFormat::Type InFormat) const
{
	switch (InFormat)
	{
	case ERawImageFormat::BGRA8:
	case ERawImageFormat::RGBA16:
	case ERawImageFormat::RGBA16F:
		return true;
	default:
		// Other formats do not currently have a EMediaTextureSampleFormat match.
		return false;
	}
}

bool FGenericImgMediaReader::GetFrameInfoFromImage(const FString& ImagePath, const FImageInfo& ImageInfo, FImgMediaFrameInfo& OutInfo)
{
	if (!IsSupportedFormat(ImageInfo.Format))
	{
		return false;
	}

	const FString Extension = FPaths::GetExtension(ImagePath).ToLower();

	if (Extension == TEXT("bmp"))
	{
		OutInfo.FormatName = TEXT("BMP");
	}
	else if ((Extension == TEXT("jpg")) || (Extension == TEXT("jpeg")))
	{
		OutInfo.FormatName = TEXT("JPEG");
	}
	else if (Extension == TEXT("png"))
	{
		OutInfo.FormatName = TEXT("PNG");
	}
	else
	{
		UE_LOGF(LogImgMedia, Warning, "FGenericImgMediaReader: Unsupported file format in %ls", *ImagePath);
		return false;
	}

	if (ImageInfo.NumSlices > 1)
	{
		UE_LOGF(LogImgMedia, Warning, "FGenericImgMediaReader: Unsupported texture arrays or 3D textures in %ls", *ImagePath);
		return false;
	}

	// get file info
	const UImgMediaSettings* Settings = GetDefault<UImgMediaSettings>();
	OutInfo.CompressionName = TEXT("");
	OutInfo.Dim.X = ImageInfo.GetWidth();
	OutInfo.Dim.Y = ImageInfo.GetHeight();
	OutInfo.UncompressedSize = ImageInfo.GetImageSizeBytes();
	OutInfo.NumMipLevels = 1;
	OutInfo.FrameRate = Settings->DefaultFrameRate;
	OutInfo.Srgb = (ImageInfo.GetGammaSpace() == EGammaSpace::sRGB);
	OutInfo.NumChannels = ERawImageFormat::NumChannels(ImageInfo.Format);
	OutInfo.NumBytesPerPixel = static_cast<SIZE_T>(ImageInfo.GetBytesPerPixel());
	OutInfo.bHasTiles = false;
	OutInfo.TileDimensions = OutInfo.Dim;
	OutInfo.NumTiles = FIntPoint(1, 1);
	OutInfo.TileBorder = 0;

	return true;
}

/* FGenericImgMediaReader structors
 *****************************************************************************/

FGenericImgMediaReader::FGenericImgMediaReader(const TSharedRef<FImgMediaLoader, ESPMode::ThreadSafe>& InLoader)
	: LoaderPtr(InLoader)
{ }


/* FGenericImgMediaReader interface
 *****************************************************************************/

bool FGenericImgMediaReader::GetFrameInfo(const FString& ImagePath, FImgMediaFrameInfo& OutInfo)
{
	FImage Image;
	if(FImageUtils::LoadImage(*ImagePath, Image))
	{
		return GetFrameInfoFromImage(ImagePath, Image, OutInfo);
	}

	return false;
}


bool FGenericImgMediaReader::ReadFrame(int32 FrameId, const TMap<int32, FMediaTileSelection>& InMipTiles, TSharedPtr<FImgMediaFrame, ESPMode::ThreadSafe> OutFrame)
{
	const TSharedPtr<FImgMediaLoader, ESPMode::ThreadSafe> Loader = LoaderPtr.Pin();
	if (!Loader.IsValid() || InMipTiles.IsEmpty())
	{
		return false;
	}

	// Generic reader handles single-mip BMP/JPG/PNG sequences; only mip 0 is meaningful.
	const FMediaTileSelection* Selection = InMipTiles.Find(0);
	if (!Selection || OutFrame->MipTilesPresent.Contains(0))
	{
		return true;
	}

	const FString& ImagePath = Loader->GetImagePath(FrameId);

	FImage Image;
	if (!FImageUtils::LoadImage(*ImagePath, Image))
	{
		UE_LOGF(LogImgMedia, Warning, "FGenericImgMediaReader: Failed to load image %ls", *ImagePath);
		return false;
	}

	FImgMediaFrameInfo Info;
	if (!GetFrameInfoFromImage(ImagePath, Image, Info))
	{
		UE_LOGF(LogImgMedia, Warning, "FGenericImgMediaReader: Failed to obtain frame info, cancelling %ls read.", *ImagePath);
		return false;
	}

	const SIZE_T NumBytesPerPixel = Loader->GetNumBytesPerPixel();
	const FIntPoint BaseLevelDim = Loader->GetSequenceDim();

	if (Image.GetBytesPerPixel() != NumBytesPerPixel)
	{
		UE_LOGF(LogImgMedia, Warning, "FGenericImgMediaReader: Mismatched bytes per pixel, cancelling %ls read.", *ImagePath);
		return false;
	}
	if (Image.GetWidth() != BaseLevelDim.X || Image.GetHeight() != BaseLevelDim.Y)
	{
		UE_LOGF(LogImgMedia, Warning, "FGenericImgMediaReader: Mismatched expected image size, cancelling %ls read.", *ImagePath);
		return false;
	}

	EMediaTextureSampleFormat Format;
	switch (Image.Format)
	{
	case ERawImageFormat::BGRA8:   Format = EMediaTextureSampleFormat::CharBGRA;  break;
	case ERawImageFormat::RGBA16:  Format = EMediaTextureSampleFormat::RGBA16;    break;
	case ERawImageFormat::RGBA16F: Format = EMediaTextureSampleFormat::FloatRGBA; break;
	default:
		UE_LOGF(LogImgMedia, Warning, "FGenericImgMediaReader: Unsupported image format, cancelling %ls read.", *ImagePath);
		return false;
	}

	if (!OutFrame->Data.IsValid())
	{
		const SIZE_T AllocSize = Image.GetSliceSizeBytes();
		void* Buffer = FMemory::Malloc(AllocSize, PLATFORM_CACHE_LINE_SIZE);
		OutFrame->SetInfo(Info);
		OutFrame->Data = MakeShareable(Buffer, [](void* ObjectToDelete) { FMemory::Free(ObjectToDelete); });
		OutFrame->MipTilesPresent.Reset();
		OutFrame->Stride = BaseLevelDim.X * NumBytesPerPixel;
		OutFrame->Format = Format;
	}

	FMemory::Memcpy(OutFrame->Data.Get(), Image.GetPixelPointer(0, 0), Image.GetSliceSizeBytes());
	OutFrame->MipTilesPresent.Emplace(0, *Selection);
	OutFrame->NumTilesRead++;
	return true;
}
