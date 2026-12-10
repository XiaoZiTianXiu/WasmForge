// (C)2026 Epic Games, Inc. All rights reserved
//   Licenced under the Unreal Engine EULA 
#pragma once

#include "Engine/Engine.h"
#include "Rendering/SlateRenderer.h"
#include "AudioMixerDevice.h"
#include "RHIFwd.h"
#include "PixelFormat.h"

#if PLATFORM_ANDROID
#include <android/log.h>
#include <android_native_app_glue.h>
#include "Android/AndroidPlatformFile.h"
#include "Android/AndroidJNI.h"
#include "Android/AndroidApplication.h"
#endif

#include "egttypes.h"
#include "binktiny.h"
#include "BinkRHI.h"

class IMovieStreamer;

extern BINKMEDIAPLAYER_API EPixelFormat bink_force_pixel_format;
extern BINKMEDIAPLAYER_API FString BinkUE4CookOnTheFlyPath(FString path, const TCHAR *filename);
extern BINKMEDIAPLAYER_API bool BinkInitialize();

// Same signature as the public BinkMediaPlayer.h typedef, which this module only includes under BINKPLUGIN_UE4_EDITOR.
typedef FString (*FBinkRetryOnFailureFunction)(const FString& FailedPath, int32 RetryIndex);

// Mirrors the public declaration so the definition keeps its dllexport in a game build.
extern BINKMEDIAPLAYER_API void BinkMediaSetFilenameRetryOnFailure(FBinkRetryOnFailureFunction Callback);

// Asks the game's retry callback for retry RetryIndex of a movie whose normal path FailedPath did not open; empty means stop and report the error.
FString BinkGetRetryMoviePath(const FString& FailedPath, int32 RetryIndex);

// Mirrors the declaration in the public BinkMediaPlayer.h, which this module only includes under
// BINKPLUGIN_UE4_EDITOR, so without this the definition loses its dllexport in a game build.
extern BINKMEDIAPLAYER_API TSharedPtr<IMovieStreamer, ESPMode::ThreadSafe> BinkGetMovieStreamer();

static int GetNumSpeakers() 
{
	if (!GEngine || !GEngine->GetAudioDeviceManager())
	{
		return 2;
	}
	FAudioDevice *dev = FAudioDevice::GetMainAudioDevice().GetAudioDevice();
	if (dev) {
		Audio::FMixerDevice *mix = static_cast<Audio::FMixerDevice*>(dev);
		if (mix) {
			return mix->GetNumDeviceChannels();
		}
	}
	return 2;
}

DECLARE_LOG_CATEGORY_EXTERN(LogBink, Log, All);

// Per-frame overlay draw request, populated during UBinkMediaPlayer::Tick and
// consumed by UBinkFunctionLibrary::Bink_DrawOverlays on the same game thread tick.
struct FBinkOverlayJob
{
	class UBinkMediaPlayer* Player;
	float ulx, uly, lrx, lry;
};

extern TArray<FBinkOverlayJob> PendingBinkOverlays;

// ---------------------------------------------------------------------------
// Shared helpers to eliminate duplicate logic across BinkMediaPlayer,
// BinkFunctionLibrary, and BinkMovieStreamer.
// ---------------------------------------------------------------------------

// Queries HDR CVars on the render thread and returns tonemap mode + output nits, and the color conversion
// for that output (see BinkGetHDRColorConvert). bRec709Colors is the "Bink HDR is Rec.709" setting of the
// player or the startup movies that the draw is for.
// Call from the render thread only.
BINKMEDIAPLAYER_API void BinkGetHDRSettings(bool bRec709Colors, int32& OutTonemap, int32& OutNits, EBinkHDRColorConvert& OutColorConvert);

// The color conversion for drawing an HDR Bink to a Rec.2020 target (PQ) or to a Rec.709 one (SDR, scRGB, a texture
// in the engine's working color space). bRec709Colors: the Bink was made from Rec.709 colors, not the Rec.2020
// ones an HDR Bink is defined to store.
BINKMEDIAPLAYER_API EBinkHDRColorConvert BinkGetHDRColorConvert(bool bRec2020Target, bool bRec709Colors);

// Closes a Bink handle and frees its textures on the render thread.
// Nulls out both pointers. Safe to call from the game thread.
BINKMEDIAPLAYER_API void BinkCloseOnRenderThread(struct BINK*& InOutBnk, struct FBinkTextures*& InOutTextures);

// Lists a just-opened movie under its file name so a DuplicateIfLoaded open can share it; the first open of a file is the one listed.
void BinkRegisterFilenameToBinkHandle(const FString& FileName, struct BINK* Bnk, struct FBinkTextures* Textures);

// Shares the listed movie with this file name, counting one more user, and returns false when no such movie is open.
bool BinkFindByFileName(const FString& FileName, struct BINK*& OutBnk, struct FBinkTextures*& OutTextures);

// Number of users sharing this listed movie, or 0 when it is not listed.
int32 BinkGetRefCountOfBinkHandle(struct BINK* Bnk);

// Counts one user fewer of this listed movie and returns how many are left; 0 means the caller may close it.
int32 BinkUnregisterBinkHandle(struct BINK* Bnk);

// Serializes the BinkHLOpen -> BinkHLRegisterTextureBuffers window against
// BinkHLProcess. BinkHLOpen publishes the new Bink to the global HL list with
// NULL plane buffers (BINKNOFRAMEBUFFERS); if the render thread runs
// BinkHLProcess before the texture buffers are registered, the async decode
// workers write frame data through those NULL pointers. The HL API assumes a
// single-threaded pump, but the plugin opens on the game thread while the
// render thread pumps BinkHLProcess, so this lock provides that serialization.
// Hold it around any BinkHLOpen+RegisterTextureBuffers sequence and around
// every BinkHLProcess call.
extern BINKMEDIAPLAYER_API FCriticalSection GBinkHLProcessLock;

#if PLATFORM_ANDROID
// Resolves the file and offset BinkHLOpen should use, including an APK asset in a split APK. Callers must check
// FileExists with bAllowAssets first, since without it an APK asset reads as missing. False if it cannot be read in place.
bool BinkGetAndroidMovieFile(const FString& MoviePath, FString& OutFilePath, int64& OutOffset);
#endif
