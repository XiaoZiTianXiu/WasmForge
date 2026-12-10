// (C)2026 Epic Games, Inc. All rights reserved
//   Licenced under the Unreal Engine EULA

#include "BinkMovieStreamer.h"

#include "BinkMediaPlayerPrivate.h"
#include "BinkMediaPlayer.h"
#include "BinkMoviePlayerSettings.h"

#include "HAL/PlatformFileManager.h"
#include "Misc/Optional.h"
#include "Misc/Paths.h"
#include "RenderingThread.h"
#include "BinkUE.h"

DEFINE_LOG_CATEGORY(LogBinkMoviePlayer);

FBinkMovieStreamer::FBinkMovieStreamer()
	: bnk()
	, bink_textures()
{
	MovieViewport = MakeShareable(new FMovieViewport());
	PlaybackType = MT_Normal;
}

FBinkMovieStreamer::~FBinkMovieStreamer()
{
	CloseMovie();
	Cleanup();

	FlushRenderingCommands();
	TextureFreeList.Empty();
}

bool FBinkMovieStreamer::Init(const TArray<FString>& MoviePaths, TEnumAsByte<EMoviePlaybackType> inPlaybackType)
{
	if (MoviePaths.Num() == 0)
	{
		return false;
	}
	MovieIndex   = -1;
	PlaybackType = inPlaybackType;
	StoredMoviePaths = MoviePaths;

	// Streamers are reused across plays, so a player drawn in the previous playlist would hold this one on its first clip.
	bDrawingPlayer = false;

	return OpenNextMovie();
}

FString FBinkMovieStreamer::GetMovieName()
{
	return StoredMoviePaths.IsValidIndex(MovieIndex) ? StoredMoviePaths[MovieIndex] : TEXT("");
}

bool FBinkMovieStreamer::IsLastMovieInPlaylist()
{
	return MovieIndex == StoredMoviePaths.Num() - 1;
}

void FBinkMovieStreamer::ForceCompletion()
{
	CloseMovie();
}

bool FBinkMovieStreamer::AdvanceAfterClipEnd()
{
	// Opt-in behavior, gated on SetPreCloseCallback: no black frame while the next clip (or the restarting loop clip) opens; the old picture stays up until the new one is decoded.
	bool bKeepLastPicture = false;
	{
		FScopeLock HLLock(&GBinkHLProcessLock);
		bKeepLastPicture = PreCloseCallback && PreCloseCallback();
	}

	CloseMovie(bKeepLastPicture);

	const int32 LastIndex = StoredMoviePaths.Num() - 1;

	if (MovieIndex < LastIndex)
	{
		OpenNextMovie();

		return false;
	}

	if (PlaybackType != MT_Normal)
	{
		MovieIndex = PlaybackType == MT_LoadingLoop ? StoredMoviePaths.Num() - 2 : -1;
		OpenNextMovie();

		return false;
	}

	MovieViewport->SetTexture(NULL);
	return true;
}

bool FBinkMovieStreamer::Tick(FRHICommandListBase& RHICmdList, float DeltaTime)
{
	if (!bnk)
	{
		if (AdvanceAfterClipEnd())
		{
			return true;
		}
	}

	BINKHLINFO info = {};
	BinkHLGetInfo(bnk, &info);

	// Opt-in behavior, gated on SetPreProcessCallback and SetDrawPlayer: the caller sees this clip's info before each decode and can have another player drawn instead; with neither set this does nothing.
	{
		FScopeLock HLLock(&GBinkHLProcessLock);

		if (PreProcessCallback)
		{
			FBinkMediaPlayerInfo ClipInfo;
			static_assert(sizeof(ClipInfo) == sizeof(info), "FBinkMediaPlayerInfo must match BINKHLINFO.");
			FMemory::Memcpy(&ClipInfo, &info, sizeof(info));
			PreProcessCallback(ClipInfo);
		}

		if (DrawPlayer != nullptr && DrawPlayer->bnk != nullptr && DrawPlayer->bink_textures != nullptr)
		{
			bDrawingPlayer = true;
		}
	}

	// While another player is drawn, or once one was this clip, the clip ending does not move the movie on.
	if (info.PlaybackState == 3 && !bDrawingPlayer)
	{
		if (AdvanceAfterClipEnd())
		{
			return true;
		}
	}
	if (!bnk)
	{
		return false;
	}

	// Decode the next frame for all playing Binks. During loading screens the game thread
	// DrawBinks path may not fire, so the streamer calls BinkHLProcess itself.
	{
		// Serialize against a concurrent game-thread BinkHLOpen that hasn't
		// registered its texture buffers yet (see GBinkHLProcessLock).
		BinkProcessNow();
	}

	FSlateTexture2DRHIRef* CurrentTexture = Texture.Get();
	if (CurrentTexture)
	{
		FVector2D destUpperLeft  = GetDefault<UBinkMoviePlayerSettings>()->BinkDestinationUpperLeft;
		FVector2D destLowerRight = GetDefault<UBinkMoviePlayerSettings>()->BinkDestinationLowerRight;

		if (!CurrentTexture->IsInitialized())
		{
			CurrentTexture->InitResource(RHICmdList);
		}

		FTextureRHIRef tex = CurrentTexture->GetTypedResource();
		uint32 binkw = tex.GetReference()->GetSizeX();
		uint32 binkh = tex.GetReference()->GetSizeY();
		bool is_hdr  = tex.GetReference()->GetFormat() != PF_B8G8R8A8;

		BINKHLINFO FrameInfo = {};
		BinkHLGetInfo(bnk, &FrameInfo);
		const bool bDecodedFrameReady = FrameInfo.TextureDrawFrame > 0 && FrameInfo.TextureDrawIndex < BINKMAXFRAMEBUFFERS;
		const bool bPublishFrame = bink_textures != nullptr && bDecodedFrameReady;

		if (bDrawingPlayer)
		{
			FScopeLock HLLock(&GBinkHLProcessLock);

			// Read again under the lock: SetDrawPlayer changes it under this lock.
			FBinkTextures* PlayerTextures = DrawPlayer != nullptr ? DrawPlayer->bink_textures : nullptr;
			struct BINK* PlayerBink = DrawPlayer != nullptr ? DrawPlayer->bnk : nullptr;

			if (PlayerBink != nullptr && PlayerTextures != nullptr)
			{
				int32 tonemap, out_nits;
				EBinkHDRColorConvert color_convert;
				BinkGetHDRSettings(DrawPlayer->bHDRColorsAreRec709 != 0, tonemap, out_nits, color_convert);
				PlayerTextures->SetHDRSettings(tonemap, 1.0f, out_nits, color_convert);

				// Drawn with the movie's own settings, or the player's dark background shows up black.
				PlayerTextures->SetAlphaSettings(1.0f, 0);
				PlayerTextures->SetDrawPosition(destUpperLeft.X, destUpperLeft.Y, destLowerRight.X, destLowerRight.Y);
				PlayerTextures->SetRenderTarget(tex.GetReference(), ERenderTargetLoadAction::EClear);
				PlayerTextures->Draw();
				MovieViewport->SetTexture(Texture);
			}
		}
		else if (bPublishFrame)
		{
			// A movie shared with a DuplicateIfLoaded player is also drawn by that player with its own settings, so this draw sets all of its own on every draw (that player's settings stay on the movie after it closes) and holds the lock while drawing a shared movie; an unshared movie takes no lock.
			TOptional<FScopeLock> SharedDrawLock;

			if (BinkGetRefCountOfBinkHandle(bnk) > 1)
			{
				SharedDrawLock.Emplace(&GBinkHLProcessLock);
			}

			bink_textures->SetAlphaSettings(1.0f, 0);

			int32 tonemap, out_nits;
			EBinkHDRColorConvert color_convert;
			BinkGetHDRSettings(GetDefault<UBinkMoviePlayerSettings>()->bHDRColorsAreRec709, tonemap, out_nits, color_convert);

			// The movie streamer runs its own decode+draw loop (no DrawBinks involvement),
			// so draw directly here rather than queuing to PendingBinkTextureDraws.
			bink_textures->SetHDRSettings(tonemap, 1.0f, out_nits, color_convert);
			bink_textures->SetDrawPosition(
				destUpperLeft.X, destUpperLeft.Y,
				destLowerRight.X, destLowerRight.Y);

			bink_textures->SetRenderTarget(tex.GetReference(), ERenderTargetLoadAction::EClear);

			bink_textures->Draw();
			MovieViewport->SetTexture(Texture);
		}

	}

	return false;
}

void FBinkMovieStreamer::Cleanup()
{
	FlushRenderingCommands();
	bDrawingPlayer = false;
	for (int32 TextureIndex = 0; TextureIndex < TextureFreeList.Num(); ++TextureIndex)
	{
		BeginReleaseResource(TextureFreeList[TextureIndex].Get());
	}
}

void FBinkMovieStreamer::SetPreCloseCallback(TFunction<bool()> Callback)
{
	FScopeLock HLLock(&GBinkHLProcessLock);
	PreCloseCallback = MoveTemp(Callback);
}

void FBinkMovieStreamer::SetPreProcessCallback(TFunction<void(const FBinkMediaPlayerInfo& ClipInfo)> Callback)
{
	FScopeLock HLLock(&GBinkHLProcessLock);
	PreProcessCallback = MoveTemp(Callback);
}

void FBinkMovieStreamer::SetDrawPlayer(UBinkMediaPlayer* Player)
{
	FScopeLock HLLock(&GBinkHLProcessLock);
	DrawPlayer = Player;
}

bool FBinkMovieStreamer::OpenNextMovie()
{
	MovieIndex++;
	check(StoredMoviePaths.Num() > 0 && MovieIndex < StoredMoviePaths.Num());

	U32 bufferMode  = (U32)(int)GetDefault<UBinkMoviePlayerSettings>()->BinkBufferMode;
	U32 soundTrack  = (U32)(int)GetDefault<UBinkMoviePlayerSettings>()->BinkSoundTrack;
	U32 soundStart  = (U32)GetDefault<UBinkMoviePlayerSettings>()->BinkSoundTrackStart;

	// Fixes a crash: another thread could start decoding this movie before its picture buffers exist below, and the decoder wrote into memory that was not there; UBinkMediaPlayer::Open holds the same lock the same way.
	FScopeLock HLLock(&GBinkHLProcessLock);

	IPlatformFile& PlatformFile = FPlatformFileManager::Get().GetPlatformFile();

	FString MoviePathTbl[] =
	{
		StoredMoviePaths[MovieIndex] + TEXT(".bk2")
	};
	for (int i = 0; i < (int)(sizeof(MoviePathTbl) / sizeof(MoviePathTbl[0])) && !bnk; ++i)
	{
		FString FullMoviePath = BINKMOVIEPATH + MoviePathTbl[i];
#if PLATFORM_ANDROID
		if (!IAndroidPlatformFile::GetPlatformPhysical().FileExists(*FullMoviePath, /*bAllowAssets*/ true)) {
			continue;
		}

		FString MovieFilePath;
		int64 MovieFileOffset = 0;
		if (BinkGetAndroidMovieFile(FullMoviePath, MovieFilePath, MovieFileOffset))
		{
			bnk = BinkHLOpen(TCHAR_TO_UTF8(*MovieFilePath), soundTrack, soundStart, bufferMode, (U64)MovieFileOffset);
			if (!bnk)
			{
				UE_LOGF(LogBinkMoviePlayer, Warning, "FBinkMovieStreamer::OpenNextMovie: BinkHLOpen failed for %ls (%ls at offset %lld): %s", *FullMoviePath, *MovieFilePath, MovieFileOffset, BinkGetError());
			}
		}
#else
		if (FPlatformFileManager::Get().GetPlatformFile().FileExists(*FullMoviePath)) 
		{
			FString AbsPath = PlatformFile.ConvertToAbsolutePathForExternalAppForRead(*FullMoviePath);
			bnk = BinkHLOpen(TCHAR_TO_UTF8(*AbsPath), soundTrack, soundStart, bufferMode, 0);
		}
		if (!bnk) 
		{
			FString CookPath = *BinkUE4CookOnTheFlyPath(FPaths::ConvertRelativePathToFull(BINKMOVIEPATH), *MoviePathTbl[i]);
			if (FPlatformFileManager::Get().GetPlatformFile().FileExists(*CookPath)) 
			{
				FString AbsPath = PlatformFile.ConvertToAbsolutePathForExternalAppForRead(*CookPath);
				bnk = BinkHLOpen(TCHAR_TO_UTF8(*AbsPath), soundTrack, soundStart, bufferMode, 0);
			}
		}
#endif
	}

	// Only runs when the open above failed and a game set BinkMediaSetFilenameRetryOnFailure; with no callback the loop exits on its first check.
	for (int32 RetryIndex = 0; !bnk; ++RetryIndex)
	{
		const FString RetryPath = BinkGetRetryMoviePath(BINKMOVIEPATH + MoviePathTbl[0], RetryIndex);

		if (RetryPath.IsEmpty())
		{
			break;
		}

#if PLATFORM_ANDROID
		// Resolved the same way as the movie's normal path above, so a retry path may be an asset inside the APK.
		FString RetryFilePath;
		int64 RetryFileOffset = 0;

		if (IAndroidPlatformFile::GetPlatformPhysical().FileExists(*RetryPath, /*bAllowAssets*/ true) && BinkGetAndroidMovieFile(RetryPath, RetryFilePath, RetryFileOffset))
		{
			bnk = BinkHLOpen(TCHAR_TO_UTF8(*RetryFilePath), soundTrack, soundStart, bufferMode, (U64)RetryFileOffset);
		}
#else
		if (PlatformFile.FileExists(*RetryPath))
		{
			bnk = BinkHLOpen(TCHAR_TO_UTF8(*PlatformFile.ConvertToAbsolutePathForExternalAppForRead(*RetryPath)), soundTrack, soundStart, bufferMode, 0);
		}
#endif
	}

	if (!bnk)
	{
		return false;
	}

	const float Volume = FMath::Clamp(GetDefault<UBinkMoviePlayerSettings>()->BinkVolume, 0.0f, 1.0f);
	// Skipped at the default so titles that never set it keep Bink's own open volume.
	if (Volume != 1.0f)
	{
		BinkHLVolume(bnk, Volume);
	}

	// Create CPU-side decode buffers immediately. GPU textures created lazily on first Tick.
	bink_textures = FBinkTextures::CreateCPU(bnk, nullptr);

	if (!bink_textures)
	{
		UE_LOGF(LogBinkMoviePlayer, Error, "FBinkMovieStreamer::OpenNextMovie: Failed to create CPU decode buffers.");

		// Closed while the lock is still held: no decode can reach a movie that has no picture buffers.
		BinkClose(bnk);
		bnk = nullptr;
		return false;
	}

	// The picture buffers exist now, so other threads may decode this movie again.
	HLLock.Unlock();

	// Listed so a player with DuplicateIfLoaded can share this movie; the listing changes nothing for the streamer.
	BinkRegisterFilenameToBinkHandle(FPaths::GetCleanFilename(MoviePathTbl[0]), bnk, bink_textures);

	BINKHLINFO info = {};
	BinkHLGetInfo(bnk, &info);
	FIntPoint VideoDimensions = FIntPoint(info.Width, info.Height);

	if (VideoDimensions.X > 0 && VideoDimensions.Y > 0)
	{
		EPixelFormat pixelFmt = bink_force_pixel_format == PF_Unknown
			? (EPixelFormat)GetDefault<UBinkMoviePlayerSettings>()->BinkPixelFormat
			: bink_force_pixel_format;

		if (TextureFreeList.Num() > 0)
		{
			Texture = TextureFreeList.Pop();

			if (Texture->GetWidth() != VideoDimensions.X || Texture->GetHeight() != VideoDimensions.Y)
			{
				FSlateTexture2DRHIRef* ref = Texture.Get();
				ENQUEUE_RENDER_COMMAND(UpdateMovieTexture)([ref, VideoDimensions](FRHICommandListImmediate& RHICmdList)
				{
					ref->Resize(VideoDimensions.X, VideoDimensions.Y);
				});
			}
		}
		else
		{
			const bool bCreateEmptyTexture = true;
			Texture = MakeShareable(new FSlateTexture2DRHIRef(VideoDimensions.X, VideoDimensions.Y, pixelFmt, NULL, TexCreate_RenderTargetable, bCreateEmptyTexture));
			FSlateTexture2DRHIRef* ref = Texture.Get();

			ENQUEUE_RENDER_COMMAND(InitMovieTexture)([ref](FRHICommandListImmediate& RHICmdList)
			{
				ref->InitResource(RHICmdList);
			});
		}
	}
	return true;
}

void FBinkMovieStreamer::CloseMovie(bool bKeepLastPicture)
{
	if (GetMoviePlayer() != nullptr)
	{
		BroadcastCurrentMovieClipFinished(GetMovieName());
	}

	if (Texture.IsValid())
	{
		TextureFreeList.Add(Texture);

		if (!bKeepLastPicture)
		{
			MovieViewport->SetTexture(NULL);
		}
		Texture.Reset();
	}

	if (bnk)
	{
		BinkCloseOnRenderThread(bnk, bink_textures);
	}
}
