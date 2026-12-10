// (C)2026 Epic Games, Inc. All rights reserved
//   Licenced under the Unreal Engine EULA 

#include "BinkFunctionLibrary.h"
#include "BinkMediaPlayer.h"
#include "BinkMediaPlayerPrivate.h"
#include "BinkMoviePlayerSettings.h"
#include "Engine/GameViewportClient.h"
#include "BinkMovieStreamer.h"
#include "Misc/Paths.h"
#include "MoviePlayer.h"
#include "RenderingThread.h"
#include "HAL/PlatformFileManager.h"
#include "UObject/UObjectIterator.h"
#include "BinkUE.h"
#include "HDRHelper.h"

#if PLATFORM_ANDROID
#include <android/asset_manager.h>
#include <limits.h>
#include <unistd.h>

extern AAssetManager* AndroidThunkCpp_GetAssetManager();
#endif

DEFINE_LOG_CATEGORY(LogBink);

TSharedPtr<FBinkMovieStreamer, ESPMode::ThreadSafe> GBinkMovieStreamer;

EPixelFormat bink_force_pixel_format = PF_Unknown;
static bool  bink_initialized        = false;
TArray<FBinkOverlayJob> PendingBinkOverlays;

// ---------------------------------------------------------------------------
// Shared helper implementations
// ---------------------------------------------------------------------------

TSharedPtr<IMovieStreamer, ESPMode::ThreadSafe> BinkGetMovieStreamer()
{
	return GBinkMovieStreamer;
}

EBinkHDRColorConvert BinkGetHDRColorConvert(bool bRec2020Target, bool bRec709Colors)
{
	if (bRec2020Target)
	{
		return bRec709Colors ? EBinkHDRColorConvert::Rec709ToRec2020 : EBinkHDRColorConvert::AsStored;
	}

	return bRec709Colors ? EBinkHDRColorConvert::AsStored : EBinkHDRColorConvert::Rec2020ToRec709;
}

void BinkGetHDRSettings(bool bRec709Colors, int32& OutTonemap, int32& OutNits, EBinkHDRColorConvert& OutColorConvert)
{
	static const auto CVarHDROutputEnabled    = IConsoleManager::Get().FindTConsoleVariableDataInt(TEXT("r.HDR.EnableHDROutput"));
	static const auto CVarDisplayOutputDevice = IConsoleManager::Get().FindTConsoleVariableDataInt(TEXT("r.HDR.Display.OutputDevice"));
	static const auto CVarDisplayColorGamut   = IConsoleManager::Get().FindTConsoleVariableDataInt(TEXT("r.HDR.Display.ColorGamut"));

	OutTonemap = 1;
	OutNits    = 80;

	if (GRHISupportsHDROutput && CVarHDROutputEnabled->GetValueOnRenderThread() != 0)
	{
		EDisplayOutputFormat outDev = static_cast<EDisplayOutputFormat>(CVarDisplayOutputDevice->GetValueOnRenderThread());
		float DisplayMaxLuminance  = HDRGetDisplayMaximumLuminance();
		switch (outDev)
		{
		case EDisplayOutputFormat::SDR_sRGB:
		case EDisplayOutputFormat::SDR_Rec709:
		case EDisplayOutputFormat::SDR_ExplicitGammaMapping:
			OutTonemap = 1;
			OutNits    = 80;
			break;
		case EDisplayOutputFormat::HDR_ACES_1000nit_ST2084:
			OutTonemap = 2;
			OutNits    = (int32)DisplayMaxLuminance;
			break;
		case EDisplayOutputFormat::HDR_ACES_1000nit_ScRGB:
			OutTonemap = 1;
			OutNits    = (int32)DisplayMaxLuminance;
			break;
		case EDisplayOutputFormat::HDR_ACES_2000nit_ST2084:
			OutTonemap = 2;
			OutNits    = (int32)DisplayMaxLuminance;
			break;
		case EDisplayOutputFormat::HDR_ACES_2000nit_ScRGB:
			OutTonemap = 1;
			OutNits    = (int32)DisplayMaxLuminance;
			break;
		default:
			OutTonemap = 0;
			OutNits    = 1000;
			break;
		}
	}

	// A PQ output (tonemap 2) is in the display's color gamut: a Rec.2020 target, unless the gamut is set to Rec.709,
	// which gets the conversion to Rec.709 before the PQ encode. The other gamuts are taken as Rec.2020 (Bink has no
	// conversion to them). Every other output is a Rec.709 target.
	const bool bRec2020Target = (OutTonemap == 2) && (CVarDisplayColorGamut->GetValueOnRenderThread() != (int32)EDisplayColorGamut::sRGB_D65);
	OutColorConvert = BinkGetHDRColorConvert(bRec2020Target, bRec709Colors);
}

FCriticalSection GBinkHLProcessLock;

void BinkProcessNow()
{
	FScopeLock HLLock(&GBinkHLProcessLock);
	BinkHLProcess();
}

// One open movie and the number of players using it.
struct FBinkOpenMovie
{
	struct BINK* Bnk = nullptr;
	FBinkTextures* Textures = nullptr;
	int32 RefCount = 0;
};

// Movies opened through this module, by file name; only touched under GBinkOpenMoviesLock, which never waits on a decode.
static TMap<FString, FBinkOpenMovie> GBinkOpenMovies;
static FCriticalSection GBinkOpenMoviesLock;

void BinkRegisterFilenameToBinkHandle(const FString& FileName, struct BINK* Bnk, struct FBinkTextures* Textures)
{
	FScopeLock OpenMoviesLock(&GBinkOpenMoviesLock);

	if (Bnk != nullptr && !GBinkOpenMovies.Contains(FileName))
	{
		GBinkOpenMovies.Add(FileName, FBinkOpenMovie{ Bnk, Textures, 1 });
	}
}

bool BinkFindByFileName(const FString& FileName, struct BINK*& OutBnk, struct FBinkTextures*& OutTextures)
{
	FScopeLock OpenMoviesLock(&GBinkOpenMoviesLock);
	FBinkOpenMovie* OpenMovie = GBinkOpenMovies.Find(FileName);

	if (OpenMovie == nullptr)
	{
		return false;
	}

	++OpenMovie->RefCount;
	OutBnk = OpenMovie->Bnk;
	OutTextures = OpenMovie->Textures;
	return true;
}

int32 BinkGetRefCountOfBinkHandle(struct BINK* Bnk)
{
	FScopeLock OpenMoviesLock(&GBinkOpenMoviesLock);

	for (const TPair<FString, FBinkOpenMovie>& OpenMovie : GBinkOpenMovies)
	{
		if (OpenMovie.Value.Bnk == Bnk)
		{
			return OpenMovie.Value.RefCount;
		}
	}

	return 0;
}

int32 BinkUnregisterBinkHandle(struct BINK* Bnk)
{
	FScopeLock OpenMoviesLock(&GBinkOpenMoviesLock);

	for (TMap<FString, FBinkOpenMovie>::TIterator It = GBinkOpenMovies.CreateIterator(); It; ++It)
	{
		if (It.Value().Bnk == Bnk)
		{
			if (--It.Value().RefCount > 0)
			{
				return It.Value().RefCount;
			}

			It.RemoveCurrent();
			break;
		}
	}

	return 0;
}

void BinkCloseOnRenderThread(struct BINK*& InOutBnk, struct FBinkTextures*& InOutTextures)
{
	HBINK OldBnk                = InOutBnk;
	FBinkTextures* OldTextures  = InOutTextures;
	InOutBnk      = nullptr;
	InOutTextures = nullptr;

	// A movie shared through DuplicateIfLoaded stays open until its last user closes it; a movie with a single user closes right away.
	if (OldBnk && BinkUnregisterBinkHandle(OldBnk) > 0)
	{
		return;
	}

	if (OldBnk || OldTextures)
	{
		ENQUEUE_RENDER_COMMAND(BinkClose)([OldBnk, OldTextures](FRHICommandListImmediate& RHICmdList)
		{
			// A decode started from any thread holds this lock too, so it can never run on a movie while it is being closed.
			FScopeLock HLLock(&GBinkHLProcessLock);

			// BinkClose must run BEFORE the texture buffers are freed: the bink async
			// worker threads decode directly into the CPU buffers registered via
			// BinkHLRegisterTextureBuffers, and BinkClose is what waits for any
			// in-flight frame decode to finish. Freeing the buffers first lets the
			// decoder scribble into freed memory (access violation on BinkTxx threads).
			if (OldBnk) { BinkClose(OldBnk); }
			if (OldTextures) { OldTextures->Destroy(); }
		});
	}
}

#if PLATFORM_ANDROID
bool BinkGetAndroidMovieFile(const FString& MoviePath, FString& OutFilePath, int64& OutOffset)
{
	IAndroidPlatformFile& PlatformFile = IAndroidPlatformFile::GetPlatformPhysical();
	OutFilePath = PlatformFile.FileRootPath(*MoviePath);
	OutOffset = PlatformFile.FileStartOffset(*MoviePath);
	if (OutFilePath.IsEmpty() || OutOffset < 0)
	{
		UE_LOGF(LogBinkMoviePlayer, Warning, "BinkGetAndroidMovieFile: Skipping %ls, it has no readable file and offset (compressed in the APK?).", *MoviePath);
		return false;
	}
	if (!PlatformFile.IsAsset(*MoviePath))
	{
		return true;
	}

	// readlink the asset's fd to find the APK that holds it, base or an install-time asset pack split.
	// FileStartOffset is kept because it is the movie's offset even inside an asset-backed OBB.
	AAssetManager* AssetManager = AndroidThunkCpp_GetAssetManager();
	AAsset* Asset = AssetManager ? AAssetManager_open(AssetManager, TCHAR_TO_UTF8(*OutFilePath), AASSET_MODE_UNKNOWN) : nullptr;
	if (!Asset)
	{
		UE_LOGF(LogBinkMoviePlayer, Warning, "BinkGetAndroidMovieFile: Could not open %ls through the asset manager.", *MoviePath);
		return false;
	}

	off64_t Start = 0;
	off64_t Length = 0;
	const int32 Fd = AAsset_openFileDescriptor64(Asset, &Start, &Length);
	AAsset_close(Asset);
	if (Fd < 0)
	{
		UE_LOGF(LogBinkMoviePlayer, Warning, "BinkGetAndroidMovieFile: Skipping %ls, it cannot be opened as a file descriptor, usually because it is compressed in the APK.", *MoviePath);
		return false;
	}

	ANSICHAR FdLink[32];
	FCStringAnsi::Snprintf(FdLink, sizeof(FdLink), "/proc/self/fd/%d", Fd);
	ANSICHAR ApkPath[PATH_MAX];
	const ssize_t ApkPathLength = readlink(FdLink, ApkPath, sizeof(ApkPath));
	close(Fd);
	if (ApkPathLength <= 0 || ApkPathLength >= (ssize_t)sizeof(ApkPath) || ApkPath[0] != '/')
	{
		UE_LOGF(LogBinkMoviePlayer, Warning, "BinkGetAndroidMovieFile: Could not resolve the APK holding %ls.", *MoviePath);
		return false;
	}
	ApkPath[ApkPathLength] = '\0';

	OutFilePath = UTF8_TO_TCHAR(ApkPath);
	UE_LOGF(LogBinkMoviePlayer, Verbose, "BinkGetAndroidMovieFile: %ls resolved to %ls at offset %lld.", *MoviePath, *OutFilePath, OutOffset);
	return true;
}
#endif

// ---------------------------------------------------------------------------

#if BINKPLUGIN_UE4_EDITOR
#include "Editor.h"
#include "ISettingsModule.h"
#include "Interfaces/IMainFrameModule.h"
#include "BinkMediaPlayer.h"

#define LOCTEXT_NAMESPACE "BinkMediaPlayerModule"
#endif // BINKPLUGIN_UE4_EDITOR

// Expose this function for now so we can control sound system behavior
RADEXPFUNC void RADEXPLINK BinkImmediateCloseSoundSystem( S32 onoff );  // 1 = close once no videos playing (default on desktop), 0=close in BinkFreeGlobals (default on consoles)

bool BinkInitialize() 
{
	if (bink_initialized)
	{
		return true;
	}

	int numSpeakers = GetNumSpeakers();
	if (numSpeakers <= 0) 
	{ 
		numSpeakers = 2; 
	}

	BinkImmediateCloseSoundSystem(0);
	BinkHLInit(4, 48000, (U32)numSpeakers);
	bink_initialized = true;
	return true;
}

FString BinkUE4CookOnTheFlyPath(FString path, const TCHAR *filename) 
{
	FString toPath   = FPaths::ConvertRelativePathToFull(BINKTEMPPATH) + filename;
	FString fromPath = path + filename;
	toPath   = toPath.Replace(TEXT("/./"), TEXT("/"));
	fromPath = fromPath.Replace(TEXT("/./"), TEXT("/"));
	FPlatformFileManager::Get().GetPlatformFile().CopyFile(*toPath, *fromPath);
	return toPath;
}

// Null unless a game calls BinkMediaSetFilenameRetryOnFailure, so by default a movie that fails to open is not retried.
static FBinkRetryOnFailureFunction GBinkRetryOnFailure = nullptr;

void BinkMediaSetFilenameRetryOnFailure(FBinkRetryOnFailureFunction Callback)
{
	GBinkRetryOnFailure = Callback;
}

FString BinkGetRetryMoviePath(const FString& FailedPath, int32 RetryIndex)
{
	const FBinkRetryOnFailureFunction Callback = GBinkRetryOnFailure;

	return Callback != nullptr ? Callback(FailedPath, RetryIndex) : FString();
}

struct FBinkMediaPlayerModule : IModuleInterface, FTickableGameObject
{
	virtual void StartupModule() override 
	{
		if (IsRunningCommandlet())
		{
			return;
		}

		bPluginInitialized = BinkInitialize();

		if (!bPluginInitialized)
		{
			printf("Bink Error: %s\n", BinkGetError());
		}

		GBinkMovieStreamer = MakeShareable(new FBinkMovieStreamer);
		GetMoviePlayer()->RegisterMovieStreamer(GBinkMovieStreamer);

#if BINKPLUGIN_UE4_EDITOR
		static ISettingsModule* SettingsModule = FModuleManager::GetModulePtr<ISettingsModule>("Settings");
		if (SettingsModule && !IsRunningGame())
		{
			SettingsModule->RegisterSettings("Project", "Project", "Bink Movies",
				LOCTEXT("MovieSettingsName", "Bink Movies"),
				LOCTEXT("MovieSettingsDescription", "Bink Movie player settings"),
				GetMutableDefault<UBinkMoviePlayerSettings>()
			);

			FEditorDelegates::BeginPIE.AddRaw(this, &FBinkMediaPlayerModule::HandleEditorTogglePIE);
			FEditorDelegates::EndPIE.AddRaw(this, &FBinkMediaPlayerModule::HandleEditorTogglePIE);
		}
#endif
		GetMutableDefault<UBinkMoviePlayerSettings>()->LoadConfig();
	}

	virtual void ShutdownModule() override 
	{
		if (bPluginInitialized)
		{
			BinkHLShutdown();
			if (overlayHook.IsValid() && GEngine && GEngine->GameViewport)
			{
				GEngine->GameViewport->OnDrawn().Remove(overlayHook);
			}
		}
		GBinkMovieStreamer.Reset();
#if BINKPLUGIN_UE4_EDITOR
		FEditorDelegates::BeginPIE.RemoveAll(this);
		FEditorDelegates::EndPIE.RemoveAll(this);
#endif
	}

#if BINKPLUGIN_UE4_EDITOR
	void HandleEditorTogglePIE(bool bIsSimulating)
	{
		for (TObjectIterator<UBinkMediaPlayer> It; It; ++It)
		{
			UBinkMediaPlayer* Player = *It;
			Player->Close();
			if(Player->StartImmediately)
			{
				Player->InitializePlayer();
			}
		}
	}
#endif

	virtual bool IsTickable() const override { return bPluginInitialized; }
	virtual bool IsTickableInEditor() const override { return true; }
	virtual TStatId GetStatId() const override { RETURN_QUICK_DECLARE_CYCLE_STAT(FBinkMediaPlayerModule, STATGROUP_Tickables); }

	void DrawBinks() 
	{
		// Decode all playing Binks. This runs on the render thread before
		// UpdateDeferredResource and before any editor texture render commands.
		ENQUEUE_RENDER_COMMAND(BinkProcess)([](FRHICommandListImmediate& RHICmdList)
		{
			// GBinkHLProcessLock keeps BinkHLProcess from decoding a Bink that the
			// game thread has opened but not yet registered texture buffers for.
			BinkProcessNow();
		});

		UBinkFunctionLibrary::Bink_DrawOverlays();
	}

	virtual void Tick(float DeltaTime) override 
	{
		if (GEngine && GEngine->GameViewport) 
		{
			if (overlayHook.IsValid()) 
			{
				GEngine->GameViewport->OnDrawn().Remove(overlayHook);
			}
			overlayHook = GEngine->GameViewport->OnDrawn().AddRaw(this, &FBinkMediaPlayerModule::DrawBinks);
		}
		else 
		{
			DrawBinks();
		}
	}

	FDelegateHandle overlayHook;

#if BINKPLUGIN_UE4_EDITOR
	FDelegateHandle pieBeginHook;
	FDelegateHandle pieEndHook;
#endif
	bool bPluginInitialized = false;
};

IMPLEMENT_MODULE( FBinkMediaPlayerModule, BinkMediaPlayer )

#if BINKPLUGIN_UE4_EDITOR
#undef LOCTEXT_NAMESPACE
#endif
