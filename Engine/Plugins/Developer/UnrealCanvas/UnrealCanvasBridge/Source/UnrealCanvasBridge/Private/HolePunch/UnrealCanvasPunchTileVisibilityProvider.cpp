// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "HolePunch/UnrealCanvasPunchTileVisibilityProvider.h"

#include "Assets/MediaSequenceInfo.h"
#include "Assets/MediaTileSelection.h"
#include "HAL/IConsoleManager.h"
#include "Math/UnrealMathUtility.h"
#include "MediaTexture.h"
#include "MediaTextureTracker.h"
#include "Misc/ScopeLock.h"

DEFINE_LOG_CATEGORY_STATIC(LogUnrealCanvasPunchMips, Log, All);

namespace UnrealCanvasPunchMipSelect
{
	static TAutoConsoleVariable<int32> CVarTmvMipSelect(
		TEXT("UnrealCanvas.HolePunch.TmvMipSelect"), 1,
		TEXT("1: a punched TMV decodes only the mip levels its picture is drawn at, by the size each media tier reports to ImgMedia. ")
		TEXT("0: ImgMedia decodes every level of every frame, as with no provider. Read every tick."));

	/** A LOD this close under a whole level counts as that level. Float noise at an
	 *  exact halving would otherwise ask for the level four times the size, which
	 *  the GPU gives no weight there. */
	constexpr double LodTolerance = 1e-3;

	/** Registrations alive. Game thread. */
	static int32 GLiveRegistrations = 0;

	/** Requests per sequence kept for Describe and the log, before they are forgotten. */
	constexpr int32 MaxAskedSequences = 16;
}

bool UnrealCanvasPunchMipSelect::IsEnabled()
{
	return CVarTmvMipSelect.GetValueOnGameThread() != 0;
}

int32 UnrealCanvasPunchMipSelect::FinestSampled(const FIntPoint& SourceDim, const FVector2D& DrawnSizePx, int32 NumMips)
{
	if (SourceDim.X <= 0 || SourceDim.Y <= 0 || DrawnSizePx.X <= 0.0 || DrawnSizePx.Y <= 0.0)
	{
		return 0;
	}
	// Source texels per screen pixel on the denser axis. A fitted picture has the same ratio on both.
	const double Ratio = FMath::Min(SourceDim.X / DrawnSizePx.X, SourceDim.Y / DrawnSizePx.Y);
	if (Ratio <= 1.0)
	{
		return 0;
	}
	const int32 Level = FMath::FloorToInt32(FMath::Log2(Ratio) + LodTolerance);
	return FMath::Clamp(Level, 0, FMath::Max(0, NumMips - 1));
}

bool UnrealCanvasPunchMipSelect::ShouldReport(const FIntPoint& SourceDim, const FVector2D& Reported, const FVector2D& Measured)
{
	if (Measured.X <= 0.0 || Measured.Y <= 0.0)
	{
		return false;
	}
	if (Reported.X <= 0.0 || Reported.Y <= 0.0)
	{
		return true;
	}
	if (FinestSampled(SourceDim, Measured, MAX_int32) < FinestSampled(SourceDim, Reported, MAX_int32))
	{
		return true;
	}
	const double Change = FMath::Max(FMath::Abs(Measured.X / Reported.X - 1.0), FMath::Abs(Measured.Y / Reported.Y - 1.0));
	return Change > ReportHysteresis;
}

FVector2D UnrealCanvasPunchMipSelect::DrawnSize(const FVector2D& ImageSize, const FVector2D& BoxSize, bool bTurned, double Zoom, double PixelsPerUnit)
{
	if (ImageSize.X <= 0.0 || ImageSize.Y <= 0.0 || BoxSize.X <= 0.0 || BoxSize.Y <= 0.0 || PixelsPerUnit <= 0.0)
	{
		return FVector2D::ZeroVector;
	}
	const FVector2D Upright = bTurned ? FVector2D(ImageSize.Y, ImageSize.X) : ImageSize;
	const double Fit = FMath::Min(BoxSize.X / Upright.X, BoxSize.Y / Upright.Y);
	return ImageSize * (Fit * (Zoom > 0.0 ? Zoom : 1.0) * PixelsPerUnit);
}

void FUnrealCanvasPunchTileVisibilityProvider::SetInputs(const FInputs& InInputs)
{
	{
		FScopeLock Lock(&Mutex);
		if (Inputs == InInputs)
		{
			return;
		}
		Inputs = InInputs;
	}
	// Outside the lock: the resolver's handler takes its own.
	BroadcastOnInputsChanged();
}

FUnrealCanvasPunchTileVisibilityProvider::FInputs FUnrealCanvasPunchTileVisibilityProvider::GetInputs() const
{
	FScopeLock Lock(&Mutex);
	return Inputs;
}

int32 FUnrealCanvasPunchTileVisibilityProvider::FinestRequested(const FInputs& InInputs, const FIntPoint& SourceDim, int32 NumMips)
{
	// Before the picture is drawn its size is not known, and a plan's scale is not followed: every level, as with no
	// provider. Asking for nothing would decode nothing, and the tier shows its picture only once it has a frame.
	if (InInputs.bFullResolution || InInputs.DrawnSizePx.X <= 0.0 || InInputs.DrawnSizePx.Y <= 0.0)
	{
		return 0;
	}
	return UnrealCanvasPunchMipSelect::FinestSampled(SourceDim, InInputs.DrawnSizePx, NumMips);
}

void FUnrealCanvasPunchTileVisibilityProvider::GatherVisibleTiles(const FMediaSequenceInfo& InSequenceInfo, FMediaTileVisibilityRequest& OutRequest) const
{
	if (InSequenceInfo.Dim.X <= 0 || InSequenceInfo.Dim.Y <= 0)
	{
		return;
	}
	const int32 NumMips = FMath::Max(1, InSequenceInfo.NumMipLevels);
	const int32 Finest = FinestRequested(GetInputs(), InSequenceInfo.Dim, NumMips);

	// Every tile of the finest level sampled and of each coarser one. The GPU blends a level with the next coarser,
	// and a picture that shrinks samples coarser levels before its size is reported again. Together they are about a
	// third the size of the finest.
	for (int32 Mip = Finest; Mip < NumMips; ++Mip)
	{
		OutRequest.VisibleTiles.Add(Mip, FMediaTileSelection::CreateForTargetMipLevel(
			InSequenceInfo.Dim, InSequenceInfo.TilingDescription.TileSize, Mip, /*bInDefaultVisibility*/ true));
	}
	// The finer levels are filled from the finest every frame. The texture keeps what was last written to a level, so
	// a picture that grows would otherwise blend in an older frame until its finer level is decoded. With sparse
	// output mips those levels are not resident and not sampled, and nothing is drawn into them.
	if (Finest > 0)
	{
		OutRequest.MipLevelToUpscale = OutRequest.MipLevelToUpscale >= 0 ? FMath::Min(OutRequest.MipLevelToUpscale, Finest) : Finest;
	}

	bool bChanged = false;
	{
		FScopeLock Lock(&Mutex);
		LastAsked.Finest = Finest;
		LastAsked.NumMips = NumMips;
		if (AskedBySequence.Num() >= UnrealCanvasPunchMipSelect::MaxAskedSequences && !AskedBySequence.Contains(InSequenceInfo.Name))
		{
			AskedBySequence.Reset();
		}
		FAsked& Asked = AskedBySequence.FindOrAdd(InSequenceInfo.Name);
		bChanged = Asked.Finest != Finest || Asked.NumMips != NumMips;
		Asked = LastAsked;
	}
	if (bChanged)
	{
		UE_LOGF(LogUnrealCanvasPunchMips, Log, "punch tmv mips %d..%d of %d for %ls", Finest, NumMips - 1, NumMips,
			*InSequenceInfo.Name.ToString());
	}
}

FString FUnrealCanvasPunchTileVisibilityProvider::Describe() const
{
	FScopeLock Lock(&Mutex);
	const FString Asked = LastAsked.NumMips > 0
		? FString::Printf(TEXT("%d..%d of %d"), LastAsked.Finest, LastAsked.NumMips - 1, LastAsked.NumMips)
		: FString(TEXT("none asked yet"));
	const FString Why = Inputs.bFullResolution ? FString(TEXT("plan, every level"))
		: Inputs.DrawnSizePx.X > 0.0 ? FString::Printf(TEXT("drawn %.0fx%.0f px"), Inputs.DrawnSizePx.X, Inputs.DrawnSizePx.Y)
		: FString(TEXT("not drawn yet, every level"));
	return FString::Printf(TEXT("%s (%s)"), *Asked, *Why);
}

FUnrealCanvasPunchTileVisibilityRegistration::~FUnrealCanvasPunchTileVisibilityRegistration()
{
	Reset();
}

void FUnrealCanvasPunchTileVisibilityRegistration::Register(UMediaTexture* InTexture, const TSharedRef<FUnrealCanvasPunchTileVisibilityProvider, ESPMode::ThreadSafe>& InProvider)
{
	if (IsFor(InTexture))
	{
		return;
	}
	Reset();
	if (!InTexture)
	{
		return;
	}
	// ImgMedia's player picks this up at its next open, or at once when it has this texture already (it is named in
	// the open's options, or was registered when the player opened).
	TrackerObject = MakeShared<FMediaTextureTrackerObject, ESPMode::ThreadSafe>();
	TrackerObject->TileVisibilityProvider = InProvider;
	Texture = InTexture;
	FMediaTextureTracker::Get().RegisterTexture(TrackerObject, InTexture);
	++UnrealCanvasPunchMipSelect::GLiveRegistrations;
}

void FUnrealCanvasPunchTileVisibilityRegistration::Reset()
{
	if (!TrackerObject.IsValid())
	{
		return;
	}
	// A texture already collected is fine: the tracker then finds the object by itself.
	FMediaTextureTracker::Get().UnregisterTexture(TrackerObject, Texture.Get());
	TrackerObject.Reset();
	Texture.Reset();
	--UnrealCanvasPunchMipSelect::GLiveRegistrations;
}

bool FUnrealCanvasPunchTileVisibilityRegistration::IsFor(const UMediaTexture* InTexture) const
{
	return TrackerObject.IsValid() && InTexture && Texture.Get() == InTexture;
}

int32 FUnrealCanvasPunchTileVisibilityRegistration::NumLive()
{
	return UnrealCanvasPunchMipSelect::GLiveRegistrations;
}
