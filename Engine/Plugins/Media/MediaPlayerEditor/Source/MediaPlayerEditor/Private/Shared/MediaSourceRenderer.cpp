// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MediaSourceRenderer.h"

#include "CanvasItem.h"
#include "CanvasTypes.h"
#include "DynamicRHI.h"
#include "Engine/TextureRenderTarget2D.h"
#include "GameTime.h"
#include "MediaPlayer.h"
#include "MediaSource.h"
#include "MediaTexture.h"
#include "MediaTextureTracker.h"
#include "Providers/ThumbnailTileVisibilityProvider.h"
#include "RenderingThread.h"
#include "RHICommandList.h"
#include "RHIShaderPlatform.h"
#include "TextureResource.h"
#include "UObject/Package.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(MediaSourceRenderer)

namespace UE::MediaPlayerEditor::Private
{
	// Deliberately above ThumbnailTools::DefaultThumbnailSize: the asset view scales its pool
	// entries by display height (SAssetView.cpp) and reaches ~570 px on an 8K monitor. Whatever
	// the provider does not read is upscaled, so undersizing caps real detail for every source.
	constexpr int32 ThumbnailCaptureSizePx = 1024;
}

UMediaTexture* UMediaSourceRenderer::Open(UMediaSource* InMediaSource)
{
	if ((InMediaSource != nullptr) && (InMediaSource->Validate()))
	{
		// Set up the player.
		if (MediaPlayer == nullptr)
		{
			MediaPlayer = NewObject<UMediaPlayer>(GetTransientPackage());
			MediaPlayer->OnMediaOpened.AddDynamic(this, &UMediaSourceRenderer::OnMediaOpened);
			MediaPlayer->OnMediaOpenFailed.AddDynamic(this, &UMediaSourceRenderer::OnMediaOpenFailed);
		}
		else
		{
			MediaPlayer->Close();
		}

		// Set up the texture.
		if (MediaTexture == nullptr)
		{
			MediaTexture = NewObject<UMediaTexture>(GetTransientPackage());
			MediaTexture->NewStyleOutput = true;
			// CaptureThumbnail downsamples 4-16x; without a mip chain each thumbnail pixel is a single
			// bilinear tap and aliases. Only single-mip samples generate mips (TMV keeps its own), and
			// the resource is released after the capture.
			MediaTexture->EnableGenMips = true;
		}
		else if (ThumbnailCopyFence.IsValid())
		{
			// UpdateResource() releases the resource the last thumbnail copy may still be reading. Render
			// commands run in order, so the render thread waits for the copy before that release.
			ENQUEUE_RENDER_COMMAND(MediaSourceRendererWaitForThumbnailCopy)(
				[Fence = MoveTemp(ThumbnailCopyFence)](FRHICommandListImmediate& RHICmdList)
				{
					if (!Fence->Poll())
					{
						// Submits the fence write, so the wait cannot block on work that never reaches the GPU.
						RHICmdList.ImmediateFlush(EImmediateFlushType::FlushRHIThread);
						Fence->Wait(RHICmdList, FRHIGPUMask::All());
					}
				});
		}
		MediaTexture->CurrentAspectRatio = 0.0f;
		MediaTexture->SetMediaPlayer(MediaPlayer.Get());
		MediaTexture->UpdateResource();
		MediaSource = InMediaSource;

		// Before Open() so visibility is correctly resolved on the first frame.
		RegisterTileVisibilityProvider();

		// Start playing the media.
		CurrentState = EState::Opening;
		WatchdogTimeRemaining = 10.0f;

		FMediaPlayerOptions Options;
		Options.PlayOnOpen = EMediaPlayerOptionBooleanOverride::Disabled;
		Options.Loop = EMediaPlayerOptionBooleanOverride::Disabled;
		// Let the media start at whichever time it defaults to.
		Options.SeekTimeType = EMediaPlayerOptionSeekTimeType::Ignored;
		// We don't need audio.
		Options.Tracks.Audio = -1;
		// For image media, we avoid filling the global cache which will needlessly hold onto frame data.
		Options.InternalCustomOptions.Emplace(MediaPlayerOptionValues::ImgMediaSmartCacheEnabled(), FVariant(true));
		Options.InternalCustomOptions.Emplace(MediaPlayerOptionValues::ImgMediaSmartCacheTimeToLookAhead(), FVariant(0.2f));
		bool bIsPlaying = MediaPlayer->OpenSourceWithOptions(MediaSource, Options);
		if (bIsPlaying == false)
		{
			Close();
		}
	}

	return MediaTexture.Get();
}

void UMediaSourceRenderer::Tick(float DeltaTime)
{
	if (ThumbnailCopyFence.IsValid() && ThumbnailCopyFence->Poll())
	{
		ThumbnailCopyFence.SafeRelease();
		// Open() recreates it.
		MediaTexture->ReleaseResource();
	}

	if (MediaPlayer != nullptr)
	{
		// Keep the delta time in check. We typically create a thumbnail after having selected a new source
		// and if that brought up the system file selector box the time spent in the file selector is included
		// in the delta time.
		DeltaTime = FMath::Min(DeltaTime, 0.1f);

		// Is the texture ready?
		// The aspect ratio will change when we have something.
		if (MediaTexture->CurrentAspectRatio != 0.0f)
		{
			bool bCaptured = false;
			if (MediaSource != nullptr)
			{
				// MediaTexture's output is full resolution; the source keeps a thumbnail-sized copy instead.
				bCaptured = CaptureThumbnail();
				if (bCaptured)
				{
					MediaSource->SetThumbnail(ThumbnailTarget);
				}

				// Send this event so the content browser can update our thumbnail.
				FPropertyChangedEvent EmptyPropertyChangedEvent(nullptr);
				FCoreUObjectDelegates::OnObjectPropertyChanged.Broadcast(MediaSource,
					EmptyPropertyChangedEvent);
			}
			Close();

			if (bCaptured)
			{
				// The copy is only recorded at this point. Tick() releases the resource once the GPU is past it.
				ThumbnailCopyFence = RHICreateGPUFence("MediaSourceRendererThumbnailCopy");
				ENQUEUE_RENDER_COMMAND(MediaSourceRendererWriteThumbnailCopyFence)(
					[Fence = ThumbnailCopyFence](FRHICommandListImmediate& RHICmdList)
					{
						RHICmdList.WriteGPUFence(Fence);
					});
			}
		}
		else
		{
			switch(CurrentState)
			{
				case EState::Closed:
				case EState::Errored:
				{
					break;
				}
				case EState::Opening:
				{
					// Make sure this doesn't drag on forever.
					if ((WatchdogTimeRemaining -= DeltaTime) < 0.0f)
					{
						CurrentState = EState::TimedOut;
					}
					break;
				}
				case EState::Open:
				{
					// Make sure this doesn't drag on forever.
					if ((WatchdogTimeRemaining -= DeltaTime) < 0.0f)
					{
						CurrentState = EState::TimedOut;
						return;
					}

					// Check that we have a media duration. When we have that we can assume
					// that we also know which tracks are present.
					const FTimespan MediaDuration = MediaPlayer->GetDuration();
					if (MediaDuration > FTimespan::Zero() && MediaDuration < FTimespan::MaxValue())
					{
						// Check if there is a video track.
						if (MediaPlayer->GetNumTracks(EMediaPlayerTrack::Video) <= 0 || MediaPlayer->GetTrackFormat(EMediaPlayerTrack::Video, 0) < 0)
						{
							CurrentState = EState::NotSupported;
						}
						else
						{
							// Check if the media can be seeked as we don't want the first frame
							// which is often just a black frame.
							if (MediaPlayer->SupportsSeeking())
							{
								const float kSeekPosAsDurationScale = 0.3f;

								FTimespan SeekTime = MediaDuration * kSeekPosAsDurationScale;
								// If seeking is supported, check if timeranges are as well.
								// If they are, chances are the media does not start at zero.
								if (MediaPlayer->SupportsPlaybackTimeRange())
								{
									TRange<FTimespan> Range = MediaPlayer->GetPlaybackTimeRange(EMediaTimeRangeType::Current);
									SeekTime = Range.GetLowerBoundValue();
									if (Range.GetUpperBoundValue() < FTimespan::MaxValue())
									{
										SeekTime += (Range.GetUpperBoundValue() - Range.GetLowerBoundValue()) * kSeekPosAsDurationScale;
									}
								}
								MediaPlayer->Seek(SeekTime);
							}
							MediaPlayer->Play();
							CurrentState = EState::Playing;
							WatchdogTimeRemaining = 5.0f;
						}
					}
					break;
				}
				case EState::Playing:
				{
					if ((WatchdogTimeRemaining -= DeltaTime) < 0.0f)
					{
						CurrentState = EState::TimedOut;
					}
					break;
				}
				case EState::TimedOut:
				case EState::NotSupported:
				case EState::Failed:
				{
					// Opening failed. No point in doing anything, so close everything.
					CurrentState = EState::Errored;
					Close();
					return;
				}
			}
		}
	}
}

void UMediaSourceRenderer::OnMediaOpened(FString)
{
	// Give it a moment in case the metadata is not immediately available.
	WatchdogTimeRemaining = 1.0f;
	CurrentState = EState::Open;
}

void UMediaSourceRenderer::OnMediaOpenFailed(FString)
{
	CurrentState = EState::Failed;
}

void UMediaSourceRenderer::BeginDestroy()
{
	// Teardown without a preceding Close() would leave an expired tracker entry behind.
	UnregisterTileVisibilityProvider();

	Super::BeginDestroy();
}

void UMediaSourceRenderer::Close()
{
	UnregisterTileVisibilityProvider();

	if (MediaTexture != nullptr)
	{
		MediaTexture->SetMediaPlayer(nullptr);
	}
	if (MediaPlayer != nullptr)
	{
		MediaPlayer->Close();
		MediaPlayer = nullptr;
	}
	CurrentState = EState::Closed;
	WatchdogTimeRemaining = 0.0f;
}

bool UMediaSourceRenderer::CaptureThumbnail()
{
	using UE::MediaPlayerEditor::Private::ThumbnailCaptureSizePx;

	FTextureResource* SourceResource = MediaTexture->GetResource();
	const float AspectRatio = MediaTexture->CurrentAspectRatio;
	if ((SourceResource == nullptr) || (AspectRatio <= 0.0f))
	{
		return false;
	}

	// The long edge is capped at the capture size and at the source's own size, so small sources
	// are not upscaled. Sized from the player rather than GetWidth()/GetHeight(): those follow the
	// render thread and can still describe the placeholder clear target at this point.
	const FIntPoint SourceDim = MediaPlayer->GetVideoTrackDimensions(INDEX_NONE, INDEX_NONE);
	const int32 SourceLongEdge = SourceDim.GetMax();
	const int32 LongEdge = (SourceLongEdge > 0) ? FMath::Min(ThumbnailCaptureSizePx, SourceLongEdge) : ThumbnailCaptureSizePx;
	int32 Width = LongEdge;
	int32 Height = LongEdge;
	if (AspectRatio >= 1.0f)
	{
		Height = FMath::Max(1, FMath::RoundToInt32(LongEdge / AspectRatio));
	}
	else
	{
		Width = FMath::Max(1, FMath::RoundToInt32(LongEdge * AspectRatio));
	}

	const bool bNewTarget = (ThumbnailTarget == nullptr);
	if (bNewTarget)
	{
		ThumbnailTarget = NewObject<UTextureRenderTarget2D>(GetTransientPackage());
		// The content browser draws this at 100-600 px; mips give it filtered samples instead of
		// single bilinear taps. A bilinear sampler makes each generated level a 2x2 box filter.
		ThumbnailTarget->bAutoGenerateMips = true;
		ThumbnailTarget->MipsSamplerFilter = TF_Bilinear;
	}
	if (bNewTarget || (ThumbnailTarget->SizeX != Width) || (ThumbnailTarget->SizeY != Height))
	{
		// Linear float keeps HDR values through the copy; a thumbnail needs no alpha.
		ThumbnailTarget->InitCustomFormat(Width, Height, PF_FloatR11G11B10, /*bInForceLinearGamma=*/true);
	}

	FTextureRenderTargetResource* TargetResource = ThumbnailTarget->GameThread_GetRenderTargetResource();

	// Apply the target's pending clear first; left deferred, it would run on first use and wipe the copy.
	ENQUEUE_RENDER_COMMAND(MediaSourceRendererFlushThumbnailTarget)(
		[TargetResource](FRHICommandListImmediate& RHICmdList)
		{
			TargetResource->FlushDeferredResourceUpdate(RHICmdList);
		});

	FCanvas Canvas(TargetResource, nullptr, FGameTime::GetTimeSinceAppStart(), GMaxRHIFeatureLevel);
	FCanvasTileItem Tile(FVector2D::ZeroVector, SourceResource, FVector2D(Width, Height), FLinearColor::White);
	Tile.BlendMode = SE_BLEND_Opaque;
	Canvas.DrawItem(Tile);
	Canvas.Flush_GameThread();

	// Builds the mip chain from the copy, without clearing it.
	ThumbnailTarget->UpdateResourceImmediate(/*bClearRenderTarget=*/false);

	return true;
}

void UMediaSourceRenderer::RegisterTileVisibilityProvider()
{
	if ((MediaTexture == nullptr) || TextureTrackerObject.IsValid())
	{
		return;
	}

	using UE::MediaPlayerEditor::Private::ThumbnailCaptureSizePx;
	TileVisibilityProvider = MakeShared<UE::MediaPlayerEditor::FThumbnailTileVisibilityProvider, ESPMode::ThreadSafe>(
		FIntPoint(ThumbnailCaptureSizePx, ThumbnailCaptureSizePx));

	TextureTrackerObject = MakeShared<FMediaTextureTrackerObject, ESPMode::ThreadSafe>();
	TextureTrackerObject->TileVisibilityProvider = TileVisibilityProvider;

	FMediaTextureTracker::Get().RegisterTexture(TextureTrackerObject, MediaTexture);
}

void UMediaSourceRenderer::UnregisterTileVisibilityProvider()
{
	if (TextureTrackerObject.IsValid())
	{
		// A null MediaTexture is fine - UnregisterTexture then scans for the entry.
		FMediaTextureTracker::Get().UnregisterTexture(TextureTrackerObject, MediaTexture);
		TextureTrackerObject->TileVisibilityProvider.Reset();
		TextureTrackerObject.Reset();
	}
	TileVisibilityProvider.Reset();
}
