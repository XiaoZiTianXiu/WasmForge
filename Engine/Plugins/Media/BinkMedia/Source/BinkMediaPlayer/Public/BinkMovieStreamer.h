// (C)2026 Epic Games, Inc. All rights reserved
//   Licenced under the Unreal Engine EULA
#pragma once

#include "BinkMediaPlayer.h"
#include "MoviePlayer.h"
#include "Templates/Function.h"

struct BINK;        // forward declare (HBINK = struct BINK*)
struct FBinkTextures; // opaque Bink GPU texture state

class FSlateTexture2DRHIRef;

DECLARE_LOG_CATEGORY_EXTERN(LogBinkMoviePlayer, Log, All);

class FBinkMovieStreamer : public IMovieStreamer 
{
public:
	FBinkMovieStreamer();
	virtual ~FBinkMovieStreamer();

	virtual bool Init(const TArray<FString>& MoviePaths, TEnumAsByte<EMoviePlaybackType> inPlaybackType) override;
	virtual void ForceCompletion() override;
	virtual bool Tick(FRHICommandListBase& RHICmdList, float DeltaTime) override;
	virtual TSharedPtr<class ISlateViewport> GetViewportInterface() override { return MovieViewport; }
	virtual float GetAspectRatio() const override { return (float)MovieViewport->GetSize().X / (float)MovieViewport->GetSize().Y; }
	virtual FString GetMovieName() override;
	virtual bool IsLastMovieInPlaylist() override;
	virtual void Cleanup() override;
	virtual FTextureRHIRef GetTexture() override { return (Texture.IsValid() && Texture->IsValid()) ? Texture->GetRHIRef() : nullptr; }

	FOnCurrentMovieClipFinished OnCurrentMovieClipFinishedDelegate;
	virtual FOnCurrentMovieClipFinished& OnCurrentMovieClipFinished() override { return OnCurrentMovieClipFinishedDelegate; }

	/** Opt-in: called on the movie thread as a clip ends, with the Bink decode lock held; returning true keeps that clip's last picture on screen until the next clip has one. An empty callback removes it. */
	BINKMEDIAPLAYER_API void SetPreCloseCallback(TFunction<bool()> Callback);

	/** Opt-in: called on the movie thread every frame right before the decode, with the current clip's playback info and the Bink decode lock held, so it may only make Bink calls. An empty callback removes it. */
	BINKMEDIAPLAYER_API void SetPreProcessCallback(TFunction<void(const FBinkMediaPlayerInfo& ClipInfo)> Callback);

	/** Opt-in: draws Player's current picture instead of this streamer's clip, and the clip ending no longer moves the movie on; null keeps the last picture drawn. The caller keeps Player alive while set. */
	BINKMEDIAPLAYER_API void SetDrawPlayer(UBinkMediaPlayer* Player);

	bool OpenNextMovie();

	// bKeepLastPicture leaves the closing clip's picture on screen until the next clip has one, so there is no black frame between clips.
	void CloseMovie(bool bKeepLastPicture = false);

	/** Picks the next clip after one ends. Returns true when the playlist is finished and Tick should report done. */
	bool AdvanceAfterClipEnd();

	TArray<FString> StoredMoviePaths;

	TSharedPtr<FMovieViewport> MovieViewport;
	TSharedPtr<FSlateTexture2DRHIRef, ESPMode::ThreadSafe> Texture;
	TArray<TSharedPtr<FSlateTexture2DRHIRef, ESPMode::ThreadSafe>> TextureFreeList;

	TEnumAsByte<EMoviePlaybackType> PlaybackType;
	int32 MovieIndex;

	// True once a player set with SetDrawPlayer was drawn in place of this clip; the clip ending then does not move the movie on.
	bool bDrawingPlayer = false;

	// Set with SetPreCloseCallback; read under the Bink decode lock.
	TFunction<bool()> PreCloseCallback;

	// Set with SetPreProcessCallback; called under the Bink decode lock.
	TFunction<void(const FBinkMediaPlayerInfo&)> PreProcessCallback;

	// Set with SetDrawPlayer, or null; read under the Bink decode lock.
	UBinkMediaPlayer* DrawPlayer = nullptr;

	struct BINK* bnk;           // HBINK handle
	FBinkTextures* bink_textures; // render-thread GPU texture state (lazily created)
};
