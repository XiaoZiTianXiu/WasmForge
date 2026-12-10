// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Assets/MediaTileVisibility.h"

#include "Assets/IMediaTiledSequence.h"
#include "Assets/MediaSequenceInfo.h"
#include "Containers/Array.h"
#include "CoreGlobals.h"
#include "IMediaPlayer.h"
#include "IMediaTracks.h"
#include "Math/UnrealMathUtility.h"
#include "MediaPlayer.h"
#include "MediaPlayerFacade.h"
#include "MediaTexture.h"
#include "MediaTextureTracker.h"
#include "Misc/AssertionMacros.h"
#include "Templates/SharedPointer.h"

void FMediaTileVisibilityRequest::Reset()
{
	VisibleTiles.Reset();
	MipLevelToUpscale = -1;
}

void FMediaTileVisibilityRequest::Merge(const FMediaTileVisibilityRequest& InOther)
{
	for (const TPair<int32, FMediaTileSelection>& Pair : InOther.VisibleTiles)
	{
		if (FMediaTileSelection* Existing = VisibleTiles.Find(Pair.Key))
		{
			if (Existing->GetDimensions() == Pair.Value.GetDimensions())
			{
				Existing->Include(Pair.Value);
			}
			else
			{
				// Dimension mismatch is a programming error: providers must agree on
				// per-mip tile counts derived from the sequence info. Keep the larger
				// selection so we don't silently drop coverage.
				const FIntPoint ExistingDim = Existing->GetDimensions();
				const FIntPoint OtherDim = Pair.Value.GetDimensions();
				if (OtherDim.X * OtherDim.Y > ExistingDim.X * ExistingDim.Y)
				{
					*Existing = Pair.Value;
				}
				ensureMsgf(false,
					TEXT("FMediaTileVisibilityRequest::Merge: dimension mismatch at mip %d"),
					Pair.Key);
			}
		}
		else
		{
			VisibleTiles.Add(Pair.Key, Pair.Value);
		}
	}

	if (InOther.MipLevelToUpscale >= 0)
	{
		MipLevelToUpscale = (MipLevelToUpscale >= 0)
			? FMath::Min(MipLevelToUpscale, InOther.MipLevelToUpscale)
			: InOther.MipLevelToUpscale;
	}
}

namespace UE::MediaAssets
{

namespace
{
	bool IsFullyVisible(const FMediaTileSelection& InSelection)
	{
		const FIntPoint TileDim = InSelection.GetDimensions();
		return (TileDim.X > 0) && (TileDim.Y > 0)
			&& (InSelection.NumVisibleTiles() == TileDim.X * TileDim.Y);
	}
}

namespace
{
	enum class ESequenceInfoLookup : uint8
	{
		/** Nothing tiled behind the texture. */
		NoTiledSequence,

		/** There is a tiled sequence, but it cannot describe itself - mid-open, or no video track. */
		Undescribable,

		Available,
	};

	ESequenceInfoLookup LookupSequenceInfoForTexture(const UMediaTexture* InTexture, FMediaSequenceInfo& OutSequenceInfo)
	{
		const UMediaPlayer* MediaPlayer = (InTexture != nullptr) ? InTexture->GetMediaPlayer() : nullptr;
		if (MediaPlayer == nullptr)
		{
			return ESequenceInfoLookup::NoTiledSequence;
		}

		const TSharedPtr<IMediaPlayer, ESPMode::ThreadSafe> Player = MediaPlayer->GetPlayerFacade()->GetPlayer();
		if (!Player.IsValid())
		{
			return ESequenceInfoLookup::NoTiledSequence;
		}

		IMediaTiledSequence* TiledSequence = Player->GetTiledSequence();
		if (TiledSequence == nullptr)
		{
			return ESequenceInfoLookup::NoTiledSequence;
		}

		// The texture shows whatever the selected video track produces.
		const int32 TrackIndex = Player->GetTracks().GetSelectedTrack(EMediaTrackType::Video);
		if ((TrackIndex == INDEX_NONE) || !TiledSequence->GetSequenceInfo(TrackIndex, OutSequenceInfo)
			|| (OutSequenceInfo.Dim.X <= 0) || (OutSequenceInfo.Dim.Y <= 0) || (OutSequenceInfo.NumMipLevels <= 0))
		{
			return ESequenceInfoLookup::Undescribable;
		}

		return ESequenceInfoLookup::Available;
	}
}

bool GetSequenceInfoForTexture(const UMediaTexture* InTexture, FMediaSequenceInfo& OutSequenceInfo)
{
	check(IsInGameThread());

	return LookupSequenceInfoForTexture(InTexture, OutSequenceInfo) == ESequenceInfoLookup::Available;
}

void GatherLiveTileVisibilityProviders(UMediaTexture* InTexture,
	TArray<TSharedPtr<IMediaTileVisibilityProvider, ESPMode::ThreadSafe>>& OutProviders)
{
	check(IsInGameThread());

	const TArray<TWeakPtr<FMediaTextureTrackerObject, ESPMode::ThreadSafe>>* TrackerObjects =
		(InTexture != nullptr) ? FMediaTextureTracker::Get().GetObjects(InTexture) : nullptr;
	if (TrackerObjects == nullptr)
	{
		return;
	}

	OutProviders.Reserve(OutProviders.Num() + TrackerObjects->Num());
	for (const TWeakPtr<FMediaTextureTrackerObject, ESPMode::ThreadSafe>& WeakTrackerObject : *TrackerObjects)
	{
		const TSharedPtr<FMediaTextureTrackerObject, ESPMode::ThreadSafe> TrackerObject = WeakTrackerObject.Pin();
		if (TrackerObject.IsValid() && TrackerObject->TileVisibilityProvider.IsValid()
			&& TrackerObject->TileVisibilityProvider->IsAlive())
		{
			OutProviders.Add(TrackerObject->TileVisibilityProvider);
		}
	}
}

EMediaCompleteMipResult FindFinestCompleteMipLevel(const FMediaSequenceInfo& InSequenceInfo,
	TConstArrayView<TSharedPtr<IMediaTileVisibilityProvider, ESPMode::ThreadSafe>> InProviders,
	int32& OutMipLevel)
{
	// Gather per provider and merge, as the reader's resolver does. A shared request would let
	// a provider that assigns its selection outright drop tiles an earlier one had marked.
	bool bHasProvider = false;
	FMediaTileVisibilityRequest MergedRequest;
	for (const TSharedPtr<IMediaTileVisibilityProvider, ESPMode::ThreadSafe>& Provider : InProviders)
	{
		if (!Provider.IsValid())
		{
			continue;
		}

		bHasProvider = true;

		FMediaTileVisibilityRequest ProviderRequest;
		Provider->GatherVisibleTiles(InSequenceInfo, ProviderRequest);
		MergedRequest.Merge(ProviderRequest);
	}

	if (!bHasProvider)
	{
		return EMediaCompleteMipResult::Unconstrained;
	}

	int32 FinestMipLevel = INDEX_NONE;
	for (const TPair<int32, FMediaTileSelection>& MipAndTiles : MergedRequest.VisibleTiles)
	{
		const bool bIsFiner = (FinestMipLevel == INDEX_NONE) || (MipAndTiles.Key < FinestMipLevel);
		if ((MipAndTiles.Key >= 0) && bIsFiner && IsFullyVisible(MipAndTiles.Value))
		{
			FinestMipLevel = MipAndTiles.Key;
		}
	}

	// Readers fill the upscale level completely whatever the providers asked of it, then
	// synthesize the finer mips from it. So it counts as covered, and reporting a finer one
	// would only grow the caller's surface without carrying more detail.
	if ((MergedRequest.MipLevelToUpscale >= 0) && (InSequenceInfo.NumMipLevels > 1))
	{
		const int32 UpscaleMip = FMath::Min(MergedRequest.MipLevelToUpscale, InSequenceInfo.NumMipLevels - 1);
		if ((FinestMipLevel == INDEX_NONE) || (UpscaleMip < FinestMipLevel))
		{
			FinestMipLevel = UpscaleMip;
		}
	}

	if (FinestMipLevel == INDEX_NONE)
	{
		return EMediaCompleteMipResult::Incomplete;
	}

	OutMipLevel = FinestMipLevel;
	return EMediaCompleteMipResult::Complete;
}

EMediaCompleteMipResult FindFinestCompleteMipLevel(UMediaTexture* InTexture, int32& OutMipLevel)
{
	check(IsInGameThread());

	// A tiled sequence that cannot describe itself yet is still holding parts of the frame back,
	// so it must not be reported as unconstrained - that would claim mip 0 is safe to read.
	FMediaSequenceInfo SequenceInfo;
	switch (LookupSequenceInfoForTexture(InTexture, SequenceInfo))
	{
	case ESequenceInfoLookup::NoTiledSequence:
		return EMediaCompleteMipResult::Unconstrained;

	case ESequenceInfoLookup::Undescribable:
		return EMediaCompleteMipResult::Incomplete;

	default:
		break;
	}

	TArray<TSharedPtr<IMediaTileVisibilityProvider, ESPMode::ThreadSafe>> LiveProviders;
	GatherLiveTileVisibilityProviders(InTexture, LiveProviders);

	return FindFinestCompleteMipLevel(SequenceInfo, LiveProviders, OutMipLevel);
}

} // namespace UE::MediaAssets
