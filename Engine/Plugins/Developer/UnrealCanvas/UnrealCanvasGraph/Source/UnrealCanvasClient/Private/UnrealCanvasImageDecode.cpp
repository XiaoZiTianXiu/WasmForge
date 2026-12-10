// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UnrealCanvasImageDecode.h"

#include "HAL/CriticalSection.h"
#include "HAL/FileManager.h"
#include "IImageWrapperModule.h"
#include "ImageCore.h"
#include "IImageWrapper.h"
#include "UnrealCanvasClientModule.h"
#include "UnrealCanvasFileTypes.h"
#include "Misc/Base64.h"
#include "Misc/FileHelper.h"
#include "Misc/ScopeLock.h"
#include "Modules/ModuleManager.h"

namespace
{
	/** The size to decode to, preserving aspect. Returns false when the source is already small enough. */
	bool ComputeDownscale(int32 SourceX, int32 SourceY, int32 MaxDim, int32& OutX, int32& OutY)
	{
		const int32 LongEdge = FMath::Max(SourceX, SourceY);
		if (MaxDim <= 0 || LongEdge <= MaxDim)
		{
			return false;
		}

		const double Scale = double(MaxDim) / double(LongEdge);

		// At least one pixel each way: a 4096x3 panorama strip scaled to 512 rounds its short edge to
		// zero, and an FImage with a zero dimension is not a smaller image, it is a crash.
		OutX = FMath::Max(1, FMath::RoundToInt(SourceX * Scale));
		OutY = FMath::Max(1, FMath::RoundToInt(SourceY * Scale));
		return true;
	}
}

void UnrealCanvasImageDecode::PrepareForThreadedUse()
{
	FModuleManager::Get().LoadModule(TEXT("ImageWrapper"));
}

bool UnrealCanvasImageDecode::CanDecodePath(const FString& Path)
{
	return UnrealCanvasFileTypes::IsDecodableImageExtension(UnrealCanvasFileTypes::GetExtension(Path));
}

bool UnrealCanvasImageDecode::ReadImageSize(const FString& AbsolutePath, FIntPoint& OutSize)
{
	OutSize = FIntPoint::ZeroValue;
	if (AbsolutePath.IsEmpty() || !CanDecodePath(AbsolutePath))
	{
		return false;
	}

	const FFileStatData Stat = IFileManager::Get().GetStatData(*AbsolutePath);
	if (!Stat.bIsValid || Stat.bIsDirectory)
	{
		return false;
	}

	// A file that could not be read is remembered too, as a zero size, so it is not read again in full on
	// every freshness check until it changes.
	struct FKnownSize
	{
		int64 FileSize = 0;
		FDateTime ModificationTime;
		FIntPoint Size;
	};
	static FCriticalSection KnownLock;
	static TMap<FString, FKnownSize> Known;
	{
		FScopeLock Lock(&KnownLock);
		const FKnownSize* Entry = Known.Find(AbsolutePath);
		if (Entry && Entry->FileSize == Stat.FileSize && Entry->ModificationTime == Stat.ModificationTime)
		{
			OutSize = Entry->Size;
			return OutSize.X > 0 && OutSize.Y > 0;
		}
	}

	IImageWrapperModule* ImageWrapper = FModuleManager::Get().GetModulePtr<IImageWrapperModule>(TEXT("ImageWrapper"));
	if (!ImageWrapper)
	{
		return false;
	}

	FIntPoint Size = FIntPoint::ZeroValue;
	TArray64<uint8> FileBytes;
	if (FFileHelper::LoadFileToArray(FileBytes, *AbsolutePath))
	{
		const EImageFormat Format = ImageWrapper->DetectImageFormat(FileBytes.GetData(), FileBytes.Num());
		TSharedPtr<IImageWrapper> Wrapper;
		if (Format != EImageFormat::Invalid)
		{
			Wrapper = ImageWrapper->CreateImageWrapper(Format);
		}
		// SetCompressed parses the header only; the pixels are not decoded until someone asks for them.
		if (Wrapper.IsValid() && Wrapper->SetCompressed(FileBytes.GetData(), FileBytes.Num()) && Wrapper->GetWidth() > 0 && Wrapper->GetHeight() > 0)
		{
			Size = FIntPoint(int32(Wrapper->GetWidth()), int32(Wrapper->GetHeight()));
		}
	}

	FScopeLock Lock(&KnownLock);
	Known.Add(AbsolutePath, FKnownSize{ Stat.FileSize, Stat.ModificationTime, Size });
	OutSize = Size;
	return Size.X > 0 && Size.Y > 0;
}

bool UnrealCanvasImageDecode::DecodeFile(
	const FString& AbsolutePath,
	int32 MaxDim,
	FUnrealCanvasDecodedImage& OutImage,
	FString& OutError)
{
	OutImage = FUnrealCanvasDecodedImage();
	OutError.Reset();

	if (AbsolutePath.IsEmpty())
	{
		OutError = TEXT("No file path.");
		return false;
	}

	// Extension first: this is the check that turns "the node body is mysteriously blank" into "this
	// engine has no webp decoder", which is a decision someone can make rather than a bug someone has
	// to find.
	if (!CanDecodePath(AbsolutePath))
	{
		OutError = FString::Printf(
			TEXT("No decoder for '.%s' in this engine."), *UnrealCanvasFileTypes::GetExtension(AbsolutePath));
		return false;
	}

	TArray64<uint8> FileBytes;
	if (!FFileHelper::LoadFileToArray(FileBytes, *AbsolutePath))
	{
		OutError = TEXT("File could not be read.");
		return false;
	}

	IImageWrapperModule* ImageWrapper = FModuleManager::Get().GetModulePtr<IImageWrapperModule>(TEXT("ImageWrapper"));
	if (!ImageWrapper)
	{
		// Only reachable when a background decode beat PrepareForThreadedUse; loading the module from
		// here would race the module manager, and returning is recoverable where that is not.
		OutError = TEXT("ImageWrapper module is not loaded.");
		return false;
	}

	FImage Decoded;
	if (!ImageWrapper->DecompressImage(FileBytes.GetData(), FileBytes.Num(), Decoded))
	{
		// The extension said one thing and the bytes said another: a truncated download, or a file
		// renamed rather than converted.
		OutError = TEXT("File is not a decodable image.");
		return false;
	}

	FileBytes.Empty();

	OutImage.SourceWidth = Decoded.SizeX;
	OutImage.SourceHeight = Decoded.SizeY;

	// sRGB rather than linear: these bytes go to Slate, which samples them as an sRGB texture.
	int32 TargetX = 0;
	int32 TargetY = 0;
	if (ComputeDownscale(Decoded.SizeX, Decoded.SizeY, MaxDim, TargetX, TargetY))
	{
		FImage Resized;
		FImageCore::ResizeImageAllocDest(
			Decoded, Resized, TargetX, TargetY, ERawImageFormat::BGRA8, EGammaSpace::sRGB);
		Decoded = MoveTemp(Resized);
	}
	else
	{
		Decoded.ChangeFormat(ERawImageFormat::BGRA8, EGammaSpace::sRGB);
	}

	const int64 ExpectedBytes = int64(Decoded.SizeX) * Decoded.SizeY * 4;
	if (Decoded.SizeX <= 0 || Decoded.SizeY <= 0 || Decoded.RawData.Num() != ExpectedBytes)
	{
		OutError = TEXT("Decoded image has an unexpected size.");
		return false;
	}

	// Slate's dynamic image resources take a 32-bit TArray, so this is where a TArray64 has to become
	// one. MaxDim keeps real results far below the limit; the guard is for MaxDim <= 0 on something
	// enormous, where failing beats truncating.
	if (ExpectedBytes > int64(MAX_int32))
	{
		OutError = FString::Printf(
			TEXT("Image is too large to display (%dx%d)."), Decoded.SizeX, Decoded.SizeY);
		return false;
	}

	OutImage.Width = Decoded.SizeX;
	OutImage.Height = Decoded.SizeY;
	OutImage.Pixels.SetNumUninitialized(int32(ExpectedBytes));
	FMemory::Memcpy(OutImage.Pixels.GetData(), Decoded.RawData.GetData(), ExpectedBytes);

	return true;
}

// ─────────────────────────────────────────────────────────────────────────────
// Vision encode
// ─────────────────────────────────────────────────────────────────────────────

const int32 UnrealCanvasImageDecode::MaxVisionImageBytes = 5 * 1024 * 1024;

namespace
{
	/** The four types every vision API in play accepts, by extension. Unknown means refuse: sending a
	 *  tga under a guessed media type is a 400 with a message about the media type, not about the file. */
	FString VisionMediaTypeFromPath(const FString& Path)
	{
		const FString Ext = UnrealCanvasFileTypes::GetExtension(Path);
		if (Ext == TEXT("jpg") || Ext == TEXT("jpeg")) { return TEXT("image/jpeg"); }
		if (Ext == TEXT("png"))                        { return TEXT("image/png"); }
		if (Ext == TEXT("gif"))                        { return TEXT("image/gif"); }
		if (Ext == TEXT("webp"))                       { return TEXT("image/webp"); }
		return FString();
	}

	/** Long-edge cap and JPEG quality, in the order they are tried. The first cap is the model's own
	 *  effective vision resolution; the rest are a floor for a pathological image that is still over
	 *  the ceiling at 1568 (a noise field, a photographic panorama). */
	struct FVisionTier { int32 MaxDim; int32 Quality; };
	const FVisionTier VisionTiers[] = { { 1568, 85 }, { 1024, 80 }, { 768, 75 } };

	/** BGRA pixels to compressed JPEG bytes. Empty on failure, which the caller treats as "this tier
	 *  did not work" rather than as an error -- there is always the original to fall back to. */
	TArray64<uint8> CompressJpeg(const FUnrealCanvasDecodedImage& Image, int32 Quality)
	{
		IImageWrapperModule* Module = FModuleManager::Get().GetModulePtr<IImageWrapperModule>(TEXT("ImageWrapper"));
		if (!Module)
		{
			return TArray64<uint8>();
		}

		const TSharedPtr<IImageWrapper> Wrapper = Module->CreateImageWrapper(EImageFormat::JPEG);
		if (!Wrapper.IsValid())
		{
			return TArray64<uint8>();
		}

		if (!Wrapper->SetRaw(Image.Pixels.GetData(), Image.Pixels.Num(), Image.Width, Image.Height, ERGBFormat::BGRA, 8))
		{
			return TArray64<uint8>();
		}

		return Wrapper->GetCompressed(Quality);
	}
}

bool UnrealCanvasImageDecode::EncodeForVision(
	const FString& AbsolutePath,
	FUnrealCanvasVisionImage& OutImage,
	FString& OutError)
{
	OutImage = FUnrealCanvasVisionImage();
	OutError.Reset();

	const FString MediaType = VisionMediaTypeFromPath(AbsolutePath);
	if (MediaType.IsEmpty())
	{
		OutError = FString::Printf(
			TEXT("Vision input accepts jpeg, png, gif and webp; '.%s' is none of those."),
			*UnrealCanvasFileTypes::GetExtension(AbsolutePath));
		return false;
	}

	TArray64<uint8> FileBytes;
	if (!FFileHelper::LoadFileToArray(FileBytes, *AbsolutePath))
	{
		OutError = TEXT("File could not be read.");
		return false;
	}
	if (FileBytes.Num() == 0)
	{
		OutError = TEXT("File is empty.");
		return false;
	}

	auto Finish = [&OutImage](const TArray64<uint8>& Bytes, const FString& Type, bool bDownscaled)
	{
		// FBase64 wants a 32-bit view. Everything reaching here is either under the 5 MiB ceiling or a
		// JPEG re-encode of something capped at 1568px, so this cannot be the branch that truncates.
		TArray<uint8> Narrow;
		Narrow.Append(Bytes.GetData(), int32(Bytes.Num()));

		OutImage.Base64 = FBase64::Encode(Narrow);
		OutImage.MediaType = Type;
		OutImage.EncodedBytes = Narrow.Num();
		OutImage.bDownscaled = bDownscaled;
	};

	if (FileBytes.Num() <= MaxVisionImageBytes)
	{
		// No decode at all, which is what lets a webp through: the provider decodes it, and this build
		// never has to.
		Finish(FileBytes, MediaType, /*bDownscaled*/ false);
		return true;
	}

	// Over the ceiling. Decode once at the coarsest useful size and step down only if that is still
	// too big -- each tier is a fresh decode of the file, so trying them in order costs a decode per
	// tier and stopping early is the common case.
	TArray64<uint8> Best;
	for (const FVisionTier& Tier : VisionTiers)
	{
		FUnrealCanvasDecodedImage Decoded;
		FString DecodeError;
		if (!DecodeFile(AbsolutePath, Tier.MaxDim, Decoded, DecodeError))
		{
			// No decoder for this type (an 8 MB webp), or the bytes are not what the extension claims.
			// Neither is a reason to drop the image: the provider gets the original and decides.
			break;
		}

		TArray64<uint8> Compressed = CompressJpeg(Decoded, Tier.Quality);
		if (Compressed.Num() == 0)
		{
			break;
		}

		if (Best.Num() == 0 || Compressed.Num() < Best.Num())
		{
			Best = MoveTemp(Compressed);
		}
		if (Best.Num() <= MaxVisionImageBytes)
		{
			break;
		}
	}

	if (Best.Num() > 0 && Best.Num() < FileBytes.Num())
	{
		Finish(Best, TEXT("image/jpeg"), /*bDownscaled*/ true);
		return true;
	}

	// Could not shrink it. Send the original: a provider's own limit check is authoritative and this
	// one is a heuristic, so refusing here would be this build turning down a request that works.
	Finish(FileBytes, MediaType, /*bDownscaled*/ false);
	return true;
}
