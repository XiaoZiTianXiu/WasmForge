// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Providers/ThumbnailTileVisibilityProvider.h"

#include "Assets/MediaSequenceInfo.h"
#include "Assets/MediaTileSelection.h"
#include "Math/UnrealMathUtility.h"

namespace UE::MediaPlayerEditor
{

FThumbnailTileVisibilityProvider::FThumbnailTileVisibilityProvider(FIntPoint InTargetSizePx)
	: TargetSizePx(InTargetSizePx.ComponentMax(FIntPoint(1, 1)))
{
}

void FThumbnailTileVisibilityProvider::GatherVisibleTiles(const FMediaSequenceInfo& InSequenceInfo,
	FMediaTileVisibilityRequest& OutRequest) const
{
	if (InSequenceInfo.Dim.X <= 0 || InSequenceInfo.Dim.Y <= 0
		|| InSequenceInfo.NumMipLevels <= 0)
	{
		return;
	}

	// Larger axis ratio, because the canvas picks its mip from the larger screen-space derivative.
	// Rounded up because trilinear blends floor(LOD) with floor(LOD)+1 and only mips finer than
	// Mip get synthesized. CeilLogTwo over FMath::Log2: float log2 of an exact power of two can
	// land a ULP high and cost a whole level.
	const int32 MaxLevel = InSequenceInfo.NumMipLevels - 1;
	const int32 RatioX = FMath::DivideAndRoundUp(InSequenceInfo.Dim.X, TargetSizePx.X);
	const int32 RatioY = FMath::DivideAndRoundUp(InSequenceInfo.Dim.Y, TargetSizePx.Y);
	const int32 Mip = FMath::Clamp(
		static_cast<int32>(FMath::CeilLogTwo(static_cast<uint32>(FMath::Max(RatioX, RatioY)))),
		0, MaxLevel);

	// A draw smaller than the capture size lands on a coarser mip than Mip, and nothing else
	// fills those. The whole tail is under half the bytes of Mip itself.
	for (int32 MipLevel = Mip; MipLevel <= MaxLevel; ++MipLevel)
	{
		OutRequest.VisibleTiles.Add(MipLevel,
			FMediaTileSelection::CreateForTargetMipLevel(InSequenceInfo.Dim,
				InSequenceInfo.TilingDescription.TileSize, MipLevel, /*bInDefaultVisibility=*/ true));
	}

	OutRequest.MipLevelToUpscale = Mip;
}

bool FThumbnailTileVisibilityProvider::IsAlive() const
{
	// Unconditional: the owning UMediaSourceRenderer's TSharedPtr is the only lifetime control.
	return true;
}

} // namespace UE::MediaPlayerEditor
