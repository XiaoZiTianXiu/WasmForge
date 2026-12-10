// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "MediaSourceRendererInterface.h"
#include "RHIResources.h"
#include "TickableEditorObject.h"
#include "Templates/SharedPointer.h"
#include "UObject/Object.h"

#include "MediaSourceRenderer.generated.h"

class UMediaPlayer;
class UMediaSource;
class UMediaTexture;
class UTextureRenderTarget2D;
struct FMediaTextureTrackerObject;

namespace UE::MediaPlayerEditor { class FThumbnailTileVisibilityProvider; }

/** Renders a media source to a texture in editor builds. */
UCLASS()
class UMediaSourceRenderer : public UObject
	, public IMediaSourceRendererInterface
	, public FTickableEditorObject
{
	GENERATED_BODY()

public:
	/** IMediaSourceRendererInterface interface */
	virtual UMediaTexture* Open(UMediaSource* InMediaSource) override;

	/** FTickableEditorObject interface */
	virtual void Tick(float DeltaTime) override;
	virtual TStatId GetStatId() const override { RETURN_QUICK_DECLARE_CYCLE_STAT(UMediaSourceRenderer, STATGROUP_Tickables); }

	/** UObject interface */
	virtual void BeginDestroy() override;

private:
	/**
	 * Cleans everything up.
	 * The media texture object remains so it can be reused.
	 */
	void Close();

	/**
	 * Copies the frame MediaTexture currently shows into ThumbnailTarget, a thumbnail-sized
	 * texture the media source can keep instead of MediaTexture, whose output matches the
	 * source's full resolution. Returns false if there is nothing to copy.
	 */
	bool CaptureThumbnail();

	/**
	 * Publishes a capture-sized tile-visibility request for MediaTexture via FMediaTextureTracker.
	 * Tiled/mipped readers otherwise default to loading every mip and tile of the source.
	 * No-op when there is no texture or a provider is already registered.
	 */
	void RegisterTileVisibilityProvider();

	/** Drops the tracker registration and the provider. Safe to call when never registered. */
	void UnregisterTileVisibilityProvider();

	/** Holds the player we are using. */
	UPROPERTY(Transient)
	TObjectPtr<UMediaPlayer> MediaPlayer = nullptr;

	/** Holds the media source we are using. */
	UPROPERTY(Transient)
	TObjectPtr<UMediaSource> MediaSource = nullptr;

	/** Holds the media texture we are using. */
	UPROPERTY(Transient)
	TObjectPtr<UMediaTexture> MediaTexture = nullptr;

	/** Thumbnail-sized copy of the rendered frame, handed to the media source as its thumbnail. */
	UPROPERTY(Transient)
	TObjectPtr<UTextureRenderTarget2D> ThumbnailTarget = nullptr;

	/** Tile-visibility provider handed to tiled/mipped readers. Null while unregistered. */
	TSharedPtr<UE::MediaPlayerEditor::FThumbnailTileVisibilityProvider, ESPMode::ThreadSafe> TileVisibilityProvider;

	/** Tracker entry binding TileVisibilityProvider to MediaTexture. Null while unregistered. */
	TSharedPtr<FMediaTextureTrackerObject, ESPMode::ThreadSafe> TextureTrackerObject;

	/**
	 * Written after the thumbnail copy. MediaTexture's resource is released once it signals: the
	 * copy reads that resource's samples and output on the GPU, and releasing the resource can free
	 * them before the GPU is done. Null when no release is pending.
	 */
	FGPUFenceRHIRef ThumbnailCopyFence;

	enum class EState
	{
		Closed,
		Opening,
		Open,
		Playing,
		NotSupported,
		Failed,
		TimedOut,
		Errored
	};
	EState CurrentState = EState::Closed;
	float WatchdogTimeRemaining = 0.0f;
	UFUNCTION()
	void OnMediaOpened(FString InURL);
	UFUNCTION()
	void OnMediaOpenFailed(FString InURL);
};
