// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

/**
 * An image file turned into pixels Slate can upload.
 *
 * BGRA8, sRGB-encoded, tightly packed -- the layout `FSlateRenderer::GenerateDynamicImageResource`
 * expects, so a caller hands this straight to a brush with no further conversion.
 */
struct FUnrealCanvasDecodedImage
{
	int32 Width = 0;
	int32 Height = 0;

	/** Width * Height * 4 bytes, BGRA order. */
	TArray<uint8> Pixels;

	/** Dimensions of the file on disk, before any downscale. Kept so a viewer can report the real
	 *  resolution rather than the resolution it happens to be showing. */
	int32 SourceWidth = 0;
	int32 SourceHeight = 0;

	bool IsValid() const { return Width > 0 && Height > 0 && Pixels.Num() == int64(Width) * Height * 4; }
};

/**
 * An image file turned into what a vision API wants: base64 of a compressed image, and the media
 * type of the bytes that were actually encoded -- which is NOT always the file's own, because an
 * oversized image is re-encoded as JPEG on the way out.
 */
struct FUnrealCanvasVisionImage
{
	FString Base64;

	/** `image/png`, `image/jpeg`, `image/gif`, `image/webp`. Describes `Base64`, not the source file. */
	FString MediaType;

	/** Compressed size before base64, so a diagnostic can say how big the thing it sent was. */
	int32 EncodedBytes = 0;

	/** Re-encoded smaller to fit under the ceiling. Worth surfacing: it means the model saw fewer
	 *  pixels than the file has, which is a fair question when a fine detail goes unnoticed. */
	bool bDownscaled = false;

	bool IsValid() const { return !Base64.IsEmpty() && !MediaType.IsEmpty(); }
};

/**
 * Decoding an image result to pixels.
 *
 * Lives in UnrealCanvasClient rather than beside the widgets on purpose: it depends only on ImageWrapper
 * and ImageCore, so it is testable under `-nullrhi` with no Slate and no RHI, and UnrealCanvasBridge can
 * reuse it. The Slate half -- turning these bytes into a brush -- stays in UnrealCanvasViewers.
 *
 * Deliberately not built on `FImageUtils::LoadImage`: that lives in the Engine module, and pulling
 * Engine into this one would cost exactly the headless testability the module exists to keep.
 */
namespace UnrealCanvasImageDecode
{
	/**
	 * Decodes an image file, optionally downscaling so its long edge is at most `MaxDim`.
	 *
	 * `MaxDim <= 0` means full resolution. Downscaling here rather than at draw time is what keeps a
	 * 4K generation from costing 64 MB of texture memory to show as a 200-pixel node tile; the
	 * server-generated mips (`FUnrealCanvasResultCache::FindDisplayFile`) avoid the decode entirely when
	 * one exists, and this is the fallback for when one does not.
	 *
	 * Safe to call from any thread once the ImageWrapper module is loaded -- see `PrepareForThreadedUse`.
	 * Returns false and fills `OutError` with something a user could act on.
	 */
	UNREALCANVASCLIENT_API bool DecodeFile(
		const FString& AbsolutePath,
		int32 MaxDim,
		FUnrealCanvasDecodedImage& OutImage,
		FString& OutError);

	/**
	 * Loads the ImageWrapper module so later `DecodeFile` calls can run off the game thread.
	 *
	 * Module loading is game-thread-only; without this a background decode races the module manager
	 * on first use. Call once at module startup.
	 */
	UNREALCANVASCLIENT_API void PrepareForThreadedUse();

	/**
	 * Whether `DecodeFile` has any chance with this path, judged by extension alone.
	 *
	 * Cheap enough to call before touching the disk, which is the point: it is what lets a node body
	 * say "this engine cannot show a webp" without reading four megabytes to find out.
	 */
	UNREALCANVASCLIENT_API bool CanDecodePath(const FString& Path);

	/**
	 * An image file's pixel size, read from its header without decoding the pixels.
	 *
	 * Remembered per path, a file it could not read included, and re-read only when the file's size or
	 * timestamp changes, because the run planner asks on every freshness check, not only on dispatch.
	 * False for a missing file or one this build cannot read.
	 */
	UNREALCANVASCLIENT_API bool ReadImageSize(const FString& AbsolutePath, FIntPoint& OutSize);

	/** Raw-byte ceiling at or under which a file is sent untouched. Well under the provider's ~10 MB
	 *  limit because base64 inflates by a third and one request may carry several images. Matches
	 *  `MAX_VISION_IMAGE_BYTES` in `src/lib/engine/adapters/visionImageEncode.ts`. */
	UNREALCANVASCLIENT_API extern const int32 MaxVisionImageBytes;

	/**
	 * Encodes an image file for a vision API, downscaling only when it would otherwise be too large.
	 *
	 * Under the ceiling this is a straight base64 of the file, which matters for more than speed: it
	 * needs no decoder, so a **webp** goes up intact even though nothing in this build can decode one.
	 * Over the ceiling, the image is decoded and re-encoded as JPEG at descending tiers (1568, 1024,
	 * 768 on the long edge -- the first is Claude's own effective vision resolution, so the cap costs
	 * no analysis quality) and the first result under the ceiling wins.
	 *
	 * An oversized file this build cannot decode is sent as-is rather than refused, matching the web:
	 * letting the provider judge it is strictly better than a local guess that it would have been
	 * rejected.
	 *
	 * Fails only for a file that is missing, empty, or of a type no vision API accepts -- with a reason
	 * that names the type rather than saying the image "could not be read".
	 */
	UNREALCANVASCLIENT_API bool EncodeForVision(
		const FString& AbsolutePath,
		FUnrealCanvasVisionImage& OutImage,
		FString& OutError);
}
