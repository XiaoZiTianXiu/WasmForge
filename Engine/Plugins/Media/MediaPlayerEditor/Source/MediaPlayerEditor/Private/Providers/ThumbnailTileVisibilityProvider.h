// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Assets/MediaTileVisibility.h"
#include "Math/IntPoint.h"

struct FMediaSequenceInfo;

namespace UE::MediaPlayerEditor
{

/**
 * Tile-visibility provider for one-shot offscreen thumbnail captures. Without one,
 * FImgMediaLoader::GetDesiredMipTiles falls back to "every mip, every tile" and a 16K tiled
 * sequence reads its whole mip-0 frame to produce a thumbnail.
 *
 * Reads the mip matching the capture resolution plus every coarser mip, and has the reader
 * synthesize the finer ones (MipLevelToUpscale). The thumbnail is drawn by FCanvasTileItem
 * with hardware LOD selection at whatever size the requesting widget asked for, so every mip
 * has to hold valid data.
 */
class FThumbnailTileVisibilityProvider final : public FMediaTileVisibilityProvider
{
public:
	/** @param InTargetSizePx Capture resolution; non-positive axes are clamped to 1. */
	explicit FThumbnailTileVisibilityProvider(FIntPoint InTargetSizePx);

	//~ Begin IMediaTileVisibilityProvider
	virtual void GatherVisibleTiles(const FMediaSequenceInfo& InSequenceInfo,
		FMediaTileVisibilityRequest& OutRequest) const override;

	virtual bool IsAlive() const override;
	//~ End IMediaTileVisibilityProvider

private:
	/** Capture resolution this provider resolves mips against. */
	const FIntPoint TargetSizePx;
};

} // namespace UE::MediaPlayerEditor
