// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
//
// Which mip levels of a punched TMV ImgMedia decodes. With no tile-visibility
// provider registered for its texture, ImgMedia decodes every level of every
// frame (FImgMediaLoader::GetDesiredMipTiles), about a third more than the
// picture can show. The media tier (SUnrealCanvasHolePunchMedia) reports the size its
// picture is drawn at, and the provider asks for the finest level the GPU
// samples at that size and every coarser one, and has the finer ones filled
// from it.

#pragma once

#include "CoreMinimal.h"
#include "Assets/MediaTileVisibility.h"
#include "HAL/CriticalSection.h"
#include "Templates/SharedPointer.h"
#include "UObject/WeakObjectPtr.h"

class UMediaTexture;
struct FMediaSequenceInfo;
struct FMediaTextureTrackerObject;

/** The maths of the choice, apart from the provider so it can be tested. */
namespace UnrealCanvasPunchMipSelect
{
	/** How far a picture's size must change, as a share of the size last reported,
	 *  before it is reported again, unless it needs a finer level (ShouldReport). */
	constexpr double ReportHysteresis = 0.1;

	/** UnrealCanvas.HolePunch.TmvMipSelect. Game thread. */
	bool IsEnabled();

	/**
	 * The finest mip level the GPU samples for a picture of SourceDim drawn over
	 * DrawnSizePx screen pixels, clamped to [0, NumMips - 1]. Slate draws the
	 * media texture with its LOD group's filter (anisotropic, which D3D12 blends
	 * between levels) and no mip bias, so it samples floor(LOD) and the level
	 * after. The LOD follows the axis with the most screen pixels per texel. 0 for
	 * a picture drawn at or above its own size, or a size that is not positive.
	 */
	int32 FinestSampled(const FIntPoint& SourceDim, const FVector2D& DrawnSizePx, int32 NumMips);

	/**
	 * Whether a newly measured size should replace the size last reported. A
	 * size that needs a finer level is reported at once, so the picture never
	 * samples a level that was not asked for. Any other change only past
	 * ReportHysteresis, so a size wobbling across a level's edge does not flip
	 * the level every tick. A size that is not positive (nothing drawn) is not.
	 */
	bool ShouldReport(const FIntPoint& SourceDim, const FVector2D& Reported, const FVector2D& Measured);

	/**
	 * Screen pixels a whole frame of ImageSize covers when fitted into a box of
	 * BoxSize local units, upright (turned a quarter when bTurned), scaled by Zoom
	 * and drawn at PixelsPerUnit screen pixels per local unit. In the frame's own
	 * axes. Zero for an empty image or box.
	 */
	FVector2D DrawnSize(const FVector2D& ImageSize, const FVector2D& BoxSize, bool bTurned, double Zoom, double PixelsPerUnit);
}

/**
 * ImgMedia's mip selection for one media tier's TMV. Game thread sets the
 * inputs. GatherVisibleTiles runs on ImgMedia's loader threads, possibly
 * concurrently, and reads them under Mutex.
 */
class FUnrealCanvasPunchTileVisibilityProvider final : public FMediaTileVisibilityProvider
{
public:
	struct FInputs
	{
		/** Screen pixels the whole frame covers, as last reported. Zero until the
		 *  picture has been drawn: every level is asked for until then. */
		FVector2D DrawnSizePx = FVector2D::ZeroVector;

		/** Every level, from mip 0: a Transform or Merge plan places the picture at
		 *  a scale this does not follow. */
		bool bFullResolution = false;

		bool operator==(const FInputs& Other) const
		{
			return DrawnSizePx == Other.DrawnSizePx && bFullResolution == Other.bFullResolution;
		}
	};

	/** Game thread. Tells ImgMedia when they change. */
	void SetInputs(const FInputs& InInputs);
	FInputs GetInputs() const;

	/** The finest level asked for, for a sequence of SourceDim with NumMips levels.
	 *  Every coarser level is asked for too. */
	static int32 FinestRequested(const FInputs& InInputs, const FIntPoint& SourceDim, int32 NumMips);

	/** What was last asked for, and why, for UnrealCanvas.HolePunch.Status. */
	FString Describe() const;

	//~ Begin IMediaTileVisibilityProvider
	virtual void GatherVisibleTiles(const FMediaSequenceInfo& InSequenceInfo, FMediaTileVisibilityRequest& OutRequest) const override;
	/** The registrations that point at it own it, and drop it with their texture. */
	virtual bool IsAlive() const override { return true; }
	//~ End IMediaTileVisibilityProvider

private:
	mutable FCriticalSection Mutex;
	FInputs Inputs;

	/** The last request, per sequence, for Describe and the log line a change writes. */
	struct FAsked
	{
		int32 Finest = INDEX_NONE;
		int32 NumMips = 0;
	};
	mutable TMap<FName, FAsked> AskedBySequence;
	mutable FAsked LastAsked;
};

/**
 * One media texture's registration with FMediaTextureTracker, which points
 * ImgMedia's mip selection for the texture at a provider. Unregisters when reset
 * or destroyed. Game thread.
 */
class FUnrealCanvasPunchTileVisibilityRegistration
{
public:
	UE_NONCOPYABLE(FUnrealCanvasPunchTileVisibilityRegistration);
	FUnrealCanvasPunchTileVisibilityRegistration() = default;
	~FUnrealCanvasPunchTileVisibilityRegistration();

	/** Registers Texture for Provider, after dropping any other texture. Nothing
	 *  when it is registered already. */
	void Register(UMediaTexture* InTexture, const TSharedRef<FUnrealCanvasPunchTileVisibilityProvider, ESPMode::ThreadSafe>& InProvider);

	void Reset();

	bool IsActive() const { return TrackerObject.IsValid(); }
	bool IsFor(const UMediaTexture* InTexture) const;

	/** Registrations alive, for UnrealCanvas.HolePunch.Status: a leak shows as a count
	 *  that grows as panels open and close. */
	static int32 NumLive();

private:
	TSharedPtr<FMediaTextureTrackerObject, ESPMode::ThreadSafe> TrackerObject;
	TWeakObjectPtr<UMediaTexture> Texture;
};
