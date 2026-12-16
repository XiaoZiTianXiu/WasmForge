// Copyright Epic Games, Inc. All Rights Reserved.

#include "WasmBrowserMediaPlayer.h"
#include "WasmBrowserMediaTextureSample.h"

#include "Containers/StringConv.h"
#include "IMediaEventSink.h"
#include "Misc/Guid.h"
#include "Misc/Paths.h"

#if PLATFORM_WASM
#include <emscripten/em_js.h>
#include <emscripten/proxying.h>
#include <emscripten/threading.h>
#endif

DEFINE_LOG_CATEGORY_STATIC(LogWasmBrowserMedia, Log, All);

namespace
{
	const FGuid GWasmBrowserMediaGuid(0x5741534Du, 0x464F5247u, 0x454D4544u, 0x49413031u);

	constexpr uint32 EventFlag_Opened      = 1u << 0;
	constexpr uint32 EventFlag_OpenFailed  = 1u << 1;
	constexpr uint32 EventFlag_Ended       = 1u << 2;
	constexpr uint32 EventFlag_Seeked      = 1u << 3;
	constexpr uint32 EventFlag_Resumed     = 1u << 4;
	constexpr uint32 EventFlag_Suspended   = 1u << 5;

	struct FBrowserVideoStateSnapshot
	{
		int32 ReadyState = 0;
		int32 VideoWidth = 0;
		int32 VideoHeight = 0;
		int32 Paused = 1;
		int32 Buffering = 0;
		int32 Ended = 0;
		int32 HasError = 0;
		uint32 FrameSeq = 0;
		uint32 EventMask = 0;
		double Duration = 0.0;
		double CurrentTime = 0.0;
		double PlaybackRate = 1.0;
	};
}

#if PLATFORM_WASM

EM_JS(int, WasmBrowserMedia_CreateAndOpen, (const char* UrlUtf8, int bLoop, double Volume), {
	var root = Module["wasmForgeMedia"] = Module["wasmForgeMedia"] || {
		nextId: 1,
		players: {},
		gestureUnlocked: false,
		hooksInstalled: false,
		safePlay: null
	};

	if (!root.safePlay) {
		root.safePlay = function(targetEntry) {
			if (!targetEntry || !targetEntry.video) return;
			var playPromise = targetEntry.video.play();
			if (playPromise && typeof playPromise.catch === "function") {
				playPromise.catch(function(err) {
					if (err && err.name === "NotAllowedError" && !targetEntry.video.muted) {
						targetEntry.video.muted = true;
						targetEntry.video.play().catch(function() {});
					}
				});
			}
		};
	}

	if (!root.hooksInstalled && typeof document !== "undefined") {
		root.hooksInstalled = true;

		var unlockAudio = function() {
			root.gestureUnlocked = true;
			Object.keys(root.players).forEach(function(key) {
				var entry = root.players[key];
				if (entry && entry.video && entry.desiredVolume > 0) {
					entry.video.muted = false;
					entry.video.volume = entry.desiredVolume;
				}
			});
		};
		window.addEventListener("pointerdown", unlockAudio, { passive: true });
		window.addEventListener("keydown", unlockAudio, { passive: true });

		document.addEventListener("visibilitychange", function() {
			var hidden = document.visibilityState === "hidden";
			Object.keys(root.players).forEach(function(key) {
				var entry = root.players[key];
				if (!entry || !entry.video) return;
				if (hidden) {
					if (!entry.video.paused) {
						entry.pausedByVisibility = true;
						entry.video.pause();
					}
				} else if (entry.pausedByVisibility) {
					entry.pausedByVisibility = false;
					root.safePlay(entry);
				}
			});
		});
	}

	var id = root.nextId++;
	var url = UTF8ToString(UrlUtf8);
	var lowerUrl = url.toLowerCase().split("?")[0].split("#")[0];
	var effectiveUrl = url;
	var blobUrl = null;
	if (!/^(https?:|blob:|data:)/i.test(url) && typeof FS !== "undefined" && typeof FS.analyzePath === "function" && typeof FS.readFile === "function") {
		var trimmed = url;
		while (trimmed.charAt(0) === "/") { trimmed = trimmed.slice(1); }
		var candidates = [url, "/" + trimmed];
		for (var ci = 0; ci < candidates.length; ++ci) {
			try {
				var info = FS.analyzePath(candidates[ci]);
				if (info && info.exists && info.object && !info.object.isFolder) {
					var bytes = FS.readFile(candidates[ci]);
					var mime = "video/mp4";
					if (lowerUrl.endsWith(".webm")) mime = "video/webm";
					else if (lowerUrl.endsWith(".ogv") || lowerUrl.endsWith(".ogg")) mime = "video/ogg";
					else if (lowerUrl.endsWith(".mov")) mime = "video/quicktime";
					else if (lowerUrl.endsWith(".m3u8")) mime = "application/vnd.apple.mpegurl";
					else if (lowerUrl.endsWith(".mpd")) mime = "application/dash+xml";
					blobUrl = URL.createObjectURL(new Blob([bytes], { type: mime }));
					effectiveUrl = blobUrl;
					break;
				}
			} catch (e) {}
		}
	}

	var video = document.createElement("video");
	video.playsInline = true;
	video.preload = "auto";
	video.loop = !!bLoop;
	// Start muted to satisfy browser autoplay policies; unmute once a user gesture occurs and Volume > 0.
	video.muted = !(root.gestureUnlocked && Volume > 0);
	video.volume = Math.max(0, Math.min(1, Volume));

	if (!blobUrl) {
		try {
			var parsed = new URL(effectiveUrl, window.location.href);
			if (parsed.origin !== window.location.origin) {
				video.crossOrigin = "anonymous";
			}
		} catch (e) {}
	}

	var entry = {
		id: id,
		video: video,
		blobUrl: blobUrl,
		canvas: null,
		ctx: null,
		hls: null,
		shaka: null,
		frameSeq: 0,
		eventMask: 0,
		hasError: 0,
		buffering: 1,
		desiredVolume: Math.max(0, Math.min(1, Volume)),
		pausedByVisibility: false
	};
	root.players[id] = entry;

	var scheduleFrameCallback = function() {
		if (!root.players[id]) return;
		if (typeof video.requestVideoFrameCallback === "function") {
			video.requestVideoFrameCallback(function() {
				if (!root.players[id]) return;
				entry.frameSeq = (entry.frameSeq + 1) >>> 0;
				scheduleFrameCallback();
			});
		}
	};

	video.addEventListener("loadedmetadata", function() {
		entry.buffering = 0;
		entry.eventMask |= (1 << 0);
		entry.frameSeq = (entry.frameSeq + 1) >>> 0;
		scheduleFrameCallback();
	});
	video.addEventListener("loadeddata", function() {
		entry.buffering = 0;
		entry.frameSeq = (entry.frameSeq + 1) >>> 0;
	});
	video.addEventListener("waiting", function() { entry.buffering = 1; });
	video.addEventListener("playing", function() {
		entry.buffering = 0;
		entry.eventMask |= (1 << 4);
	});
	video.addEventListener("pause", function() {
		entry.eventMask |= (1 << 5);
	});
	video.addEventListener("ended", function() {
		entry.eventMask |= (1 << 2);
	});
	video.addEventListener("seeked", function() {
		entry.eventMask |= (1 << 3);
		entry.frameSeq = (entry.frameSeq + 1) >>> 0;
	});
	video.addEventListener("timeupdate", function() {
		if (typeof video.requestVideoFrameCallback !== "function" && video.readyState >= 2) {
			entry.frameSeq = (entry.frameSeq + 1) >>> 0;
		}
	});
	video.addEventListener("error", function() {
		entry.hasError = 1;
		entry.buffering = 0;
		entry.eventMask |= (1 << 1);
		try {
			var err = video.error;
			var codeNames = { 1: "MEDIA_ERR_ABORTED", 2: "MEDIA_ERR_NETWORK", 3: "MEDIA_ERR_DECODE", 4: "MEDIA_ERR_SRC_NOT_SUPPORTED" };
			var codeLabel = err ? (codeNames[err.code] || ("CODE_" + err.code)) : "UNKNOWN";
			var q = String.fromCharCode(34);
			var avc = video.canPlayType("video/mp4; codecs=" + q + "avc1.42E01E" + q) || "no";
			var hvc1 = video.canPlayType("video/mp4; codecs=" + q + "hvc1.1.6.L93.B0" + q) || "no";
			var hev1 = video.canPlayType("video/mp4; codecs=" + q + "hev1.1.6.L93.B0" + q) || "no";
			console.warn(
				"[WasmBrowserMedia] <video> error (" + codeLabel + (err && err.message ? ": " + err.message : "") + ") for URL: " + url +
				" | canPlayType: H.264(avc1)=" + avc + ", H.265(hvc1)=" + hvc1 + ", H.265(hev1)=" + hev1 +
				". Hint: H.265/HEVC requires browser GPU hardware decoding and an hvc1 MP4 sample entry; cross-origin streams under COOP/COEP require Access-Control-Allow-Origin and Cross-Origin-Resource-Policy: cross-origin."
			);
		} catch (e) {}
	});

	if (lowerUrl.endsWith(".m3u8") && !video.canPlayType("application/vnd.apple.mpegurl") && typeof window.Hls === "function" && window.Hls.isSupported()) {
		var hls = new window.Hls();
		entry.hls = hls;
		hls.loadSource(effectiveUrl);
		hls.attachMedia(video);
	} else if ((lowerUrl.endsWith(".mpd") || lowerUrl.endsWith(".m3u8")) && typeof window.shaka !== "undefined" && window.shaka.Player) {
		var shakaPlayer = new window.shaka.Player();
		entry.shaka = shakaPlayer;
		shakaPlayer.attach(video).then(function() {
			return shakaPlayer.load(effectiveUrl);
		}).catch(function() {
			entry.hasError = 1;
			entry.eventMask |= (1 << 1);
		});
	} else {
		video.src = effectiveUrl;
		video.load();
	}

	return id;
});

EM_JS(void, WasmBrowserMedia_Close, (int Id), {
	var root = Module["wasmForgeMedia"];
	if (!root || !root.players[Id]) return;
	var entry = root.players[Id];
	delete root.players[Id];
	try {
		if (entry.hls && typeof entry.hls.destroy === "function") entry.hls.destroy();
		if (entry.shaka && typeof entry.shaka.destroy === "function") entry.shaka.destroy();
		if (entry.video) {
			entry.video.pause();
			entry.video.removeAttribute("src");
			entry.video.load();
		}
		if (entry.blobUrl) {
			URL.revokeObjectURL(entry.blobUrl);
			entry.blobUrl = null;
		}
	} catch (e) {}
});

EM_JS(void, WasmBrowserMedia_SetRate, (int Id, double Rate), {
	var root = Module["wasmForgeMedia"];
	var entry = root && root.players[Id];
	if (!entry || !entry.video) return;
	entry.pausedByVisibility = false;
	if (Rate === 0) {
		entry.video.pause();
	} else {
		entry.video.playbackRate = Math.max(0.1, Math.min(16.0, Math.abs(Rate)));
		if (root.safePlay) {
			root.safePlay(entry);
		} else {
			entry.video.play().catch(function() {});
		}
	}
});

EM_JS(void, WasmBrowserMedia_Seek, (int Id, double Seconds), {
	var root = Module["wasmForgeMedia"];
	var entry = root && root.players[Id];
	if (!entry || !entry.video) return;
	try {
		entry.video.currentTime = Math.max(0, Seconds);
	} catch (e) {}
});

EM_JS(void, WasmBrowserMedia_SetLooping, (int Id, int bLoop), {
	var root = Module["wasmForgeMedia"];
	var entry = root && root.players[Id];
	if (!entry || !entry.video) return;
	entry.video.loop = !!bLoop;
});

EM_JS(void, WasmBrowserMedia_SetVolume, (int Id, double Volume), {
	var root = Module["wasmForgeMedia"];
	var entry = root && root.players[Id];
	if (!entry || !entry.video) return;
	var clamped = Math.max(0, Math.min(1, Volume));
	entry.desiredVolume = clamped;
	entry.video.volume = clamped;
	if (clamped <= 0) {
		entry.video.muted = true;
	} else if (root.gestureUnlocked) {
		entry.video.muted = false;
	}
});

EM_JS(void, WasmBrowserMedia_QueryState, (int Id, int32_t* OutIntFields, double* OutDoubleFields), {
	// Memory64-safe pointer indexing: avoid 32-bit bitwise shifts (>> / >>>) which corrupt pointers >= 2 GiB.
	var iBase = Number(OutIntFields) / 4;
	var root = Module["wasmForgeMedia"];
	var entry = root && root.players[Id];
	if (!entry || !entry.video) {
		HEAP32[iBase + 0] = 0;
		return;
	}
	var v = entry.video;
	HEAP32[iBase + 0] = v.readyState | 0;
	HEAP32[iBase + 1] = v.videoWidth | 0;
	HEAP32[iBase + 2] = v.videoHeight | 0;
	HEAP32[iBase + 3] = v.paused ? 1 : 0;
	HEAP32[iBase + 4] = entry.buffering | 0;
	HEAP32[iBase + 5] = v.ended ? 1 : 0;
	HEAP32[iBase + 6] = entry.hasError | 0;
	HEAPU32[iBase + 7] = entry.frameSeq >>> 0;
	HEAPU32[iBase + 8] = entry.eventMask >>> 0;
	entry.eventMask = 0;

	var dBase = Number(OutDoubleFields) / 8;
	HEAPF64[dBase + 0] = (isFinite(v.duration) && v.duration >= 0) ? v.duration : 0.0;
	HEAPF64[dBase + 1] = isFinite(v.currentTime) ? v.currentTime : 0.0;
	HEAPF64[dBase + 2] = isFinite(v.playbackRate) ? v.playbackRate : 1.0;
});

EM_JS(int, WasmBrowserMedia_CopyFrameRgba, (int Id, uint8_t* DstPtr, int DstCapacity, int* OutWidth, int* OutHeight), {
	var root = Module["wasmForgeMedia"];
	var entry = root && root.players[Id];
	if (!entry || !entry.video || entry.video.readyState < 2) return 0;
	var v = entry.video;
	var w = v.videoWidth | 0;
	var h = v.videoHeight | 0;
	if (w <= 0 || h <= 0) return 0;
	var needed = w * h * 4;
	HEAP32[Number(OutWidth) / 4] = w;
	HEAP32[Number(OutHeight) / 4] = h;
	if (needed > DstCapacity) return -needed;

	if (!entry.canvas) {
		entry.canvas = document.createElement("canvas");
		entry.ctx = entry.canvas.getContext("2d", { willReadFrequently: true });
	}
	if (!entry.ctx) return 0;
	if (entry.canvas.width !== w || entry.canvas.height !== h) {
		entry.canvas.width = w;
		entry.canvas.height = h;
	}
	try {
		entry.ctx.drawImage(v, 0, 0, w, h);
		var imageData = entry.ctx.getImageData(0, 0, w, h);
		HEAPU8.set(imageData.data, Number(DstPtr));
		return needed;
	} catch (e) {
		// Cross-origin tainted canvas without CORS Access-Control-Allow-Origin headers.
		return -1;
	}
});

namespace
{
	template <typename FuncType>
	void RunOnBrowserMainThreadSync(FuncType&& Func)
	{
		if (emscripten_is_main_runtime_thread())
		{
			Func();
			return;
		}
		struct FThunk
		{
			FuncType* Fn;
		};
		FThunk Thunk{ &Func };
		emscripten_proxy_sync(
			emscripten_proxy_get_system_queue(),
			emscripten_main_runtime_thread_id(),
			[](void* Arg)
			{
				(*static_cast<FThunk*>(Arg)->Fn)();
			},
			&Thunk);
	}
}

#endif // PLATFORM_WASM

FWasmBrowserMediaPlayer::FWasmBrowserMediaPlayer(IMediaEventSink& InEventSink)
	: EventSink(InEventSink)
{
}

FWasmBrowserMediaPlayer::~FWasmBrowserMediaPlayer()
{
	Close();
}

FString FWasmBrowserMediaPlayer::ResolveBrowserUrl(const FString& RawUrl) const
{
	if (RawUrl.StartsWith(TEXT("http://"), ESearchCase::IgnoreCase) ||
		RawUrl.StartsWith(TEXT("https://"), ESearchCase::IgnoreCase) ||
		RawUrl.StartsWith(TEXT("blob:"), ESearchCase::IgnoreCase) ||
		RawUrl.StartsWith(TEXT("data:"), ESearchCase::IgnoreCase))
	{
		return RawUrl;
	}

	FString Path = RawUrl;
	if (Path.StartsWith(TEXT("file://"), ESearchCase::IgnoreCase))
	{
		Path.RightChopInline(7, EAllowShrinking::No);
	}
	Path.ReplaceInline(TEXT("\\"), TEXT("/"));
	while (Path.StartsWith(TEXT("./")))
	{
		Path.RightChopInline(2, EAllowShrinking::No);
	}
	Path.RemoveFromStart(TEXT("/"));
	return Path;
}

void FWasmBrowserMediaPlayer::Close()
{
	if (PlayerHandle != 0)
	{
#if PLATFORM_WASM
		const int32 HandleToClose = PlayerHandle;
		RunOnBrowserMainThreadSync([HandleToClose]()
		{
			WasmBrowserMedia_Close(HandleToClose);
		});
#endif
		PlayerHandle = 0;
		Samples.FlushSamples();
		CurrentUrl.Empty();
		ResolvedUrl.Empty();
		CurrentState = EMediaState::Closed;
		CurrentStatus = EMediaStatus::None;
		VideoDim = FIntPoint::ZeroValue;
		DurationSeconds = 0.0;
		CurrentTimeSeconds = 0.0;
		PlaybackRate = 0.0f;
		bHasVideoTrack = false;
		bHasAudioTrack = false;
		bLoggedCorsWarning = false;
		SelectedVideoTrack = INDEX_NONE;
		SelectedAudioTrack = INDEX_NONE;
		LastDeliveredFrameSeq = 0;
		EventSink.ReceiveMediaEvent(EMediaEvent::MediaClosed);
	}
}

FString FWasmBrowserMediaPlayer::GetInfo() const
{
	return FString::Printf(
		TEXT("WasmBrowserMedia (<video>)\nUrl: %s\nResolved: %s\nResolution: %dx%d\nDuration: %.2fs\nState: %d"),
		*CurrentUrl,
		*ResolvedUrl,
		VideoDim.X,
		VideoDim.Y,
		DurationSeconds,
		static_cast<int32>(CurrentState));
}

FGuid FWasmBrowserMediaPlayer::GetPlayerPluginGUID() const
{
	return GWasmBrowserMediaGuid;
}

FString FWasmBrowserMediaPlayer::GetStats() const
{
	return FString::Printf(TEXT("FrameSeq=%u Time=%.3fs Rate=%.2fx"), LastDeliveredFrameSeq, CurrentTimeSeconds, PlaybackRate);
}

bool FWasmBrowserMediaPlayer::Open(const FString& Url, const IMediaOptions* Options)
{
	Close();
	if (Url.IsEmpty())
	{
		return false;
	}

	CurrentUrl = Url;
	ResolvedUrl = ResolveBrowserUrl(Url);
	CurrentState = EMediaState::Preparing;
	CurrentStatus = EMediaStatus::Connecting | EMediaStatus::Buffering;
	LastDeliveredFrameSeq = 0;
	bLoggedCorsWarning = false;

#if PLATFORM_WASM
	const FTCHARToUTF8 Utf8Url(*ResolvedUrl);
	int32 NewHandle = 0;
	const bool bInitialLoop = bLooping;
	const double InitialVol = static_cast<double>(NativeVolume);
	RunOnBrowserMainThreadSync([&NewHandle, UrlStr = Utf8Url.Get(), bInitialLoop, InitialVol]()
	{
		NewHandle = WasmBrowserMedia_CreateAndOpen(UrlStr, bInitialLoop ? 1 : 0, InitialVol);
	});
	PlayerHandle = NewHandle;
	if (PlayerHandle == 0)
	{
		CurrentState = EMediaState::Error;
		EventSink.ReceiveMediaEvent(EMediaEvent::MediaOpenFailed);
		return false;
	}
	return true;
#else
	CurrentState = EMediaState::Error;
	EventSink.ReceiveMediaEvent(EMediaEvent::MediaOpenFailed);
	return false;
#endif
}

bool FWasmBrowserMediaPlayer::Open(const TSharedRef<FArchive, ESPMode::ThreadSafe>& Archive, const FString& OriginalUrl, const IMediaOptions* Options)
{
	if (!OriginalUrl.IsEmpty())
	{
		return Open(OriginalUrl, Options);
	}
	return false;
}

bool FWasmBrowserMediaPlayer::SetNativeVolume(float Volume)
{
	NativeVolume = FMath::Clamp(Volume, 0.0f, 1.0f);
#if PLATFORM_WASM
	if (PlayerHandle != 0)
	{
		const int32 Handle = PlayerHandle;
		const double Vol = static_cast<double>(NativeVolume);
		RunOnBrowserMainThreadSync([Handle, Vol]()
		{
			WasmBrowserMedia_SetVolume(Handle, Vol);
		});
	}
#endif
	return true;
}

void FWasmBrowserMediaPlayer::PollBrowserState()
{
#if PLATFORM_WASM
	if (PlayerHandle == 0)
	{
		return;
	}

	int32 IntFields[9] = {};
	double DoubleFields[3] = {};
	const int32 Handle = PlayerHandle;
	RunOnBrowserMainThreadSync([Handle, &IntFields, &DoubleFields]()
	{
		WasmBrowserMedia_QueryState(Handle, IntFields, DoubleFields);
	});

	FBrowserVideoStateSnapshot Snap;
	Snap.ReadyState = IntFields[0];
	Snap.VideoWidth = IntFields[1];
	Snap.VideoHeight = IntFields[2];
	Snap.Paused = IntFields[3];
	Snap.Buffering = IntFields[4];
	Snap.Ended = IntFields[5];
	Snap.HasError = IntFields[6];
	Snap.FrameSeq = static_cast<uint32>(IntFields[7]);
	Snap.EventMask = static_cast<uint32>(IntFields[8]);
	Snap.Duration = DoubleFields[0];
	Snap.CurrentTime = DoubleFields[1];
	Snap.PlaybackRate = DoubleFields[2];

	if (Snap.VideoWidth > 0 && Snap.VideoHeight > 0)
	{
		VideoDim = FIntPoint(Snap.VideoWidth, Snap.VideoHeight);
		bHasVideoTrack = true;
		if (SelectedVideoTrack == INDEX_NONE)
		{
			SelectedVideoTrack = 0;
		}
	}
	bHasAudioTrack = bHasVideoTrack;
	if (bHasAudioTrack && SelectedAudioTrack == INDEX_NONE)
	{
		SelectedAudioTrack = 0;
	}

	DurationSeconds = Snap.Duration;
	CurrentTimeSeconds = Snap.CurrentTime;
	CurrentStatus = Snap.Buffering ? EMediaStatus::Buffering : EMediaStatus::None;

	if (Snap.HasError)
	{
		CurrentState = EMediaState::Error;
	}
	else if (Snap.ReadyState >= 1)
	{
		if (Snap.Ended)
		{
			CurrentState = EMediaState::Stopped;
			PlaybackRate = 0.0f;
		}
		else if (Snap.Paused)
		{
			CurrentState = EMediaState::Paused;
			PlaybackRate = 0.0f;
		}
		else
		{
			CurrentState = EMediaState::Playing;
			PlaybackRate = static_cast<float>(Snap.PlaybackRate);
		}
	}

	if (Snap.EventMask & EventFlag_Opened)
	{
		EventSink.ReceiveMediaEvent(EMediaEvent::TracksChanged);
		EventSink.ReceiveMediaEvent(EMediaEvent::MediaOpened);
	}
	if (Snap.EventMask & EventFlag_OpenFailed)
	{
		UE_LOG(LogWasmBrowserMedia, Warning, TEXT("Browser <video> failed to open URL: %s"), *ResolvedUrl);
		EventSink.ReceiveMediaEvent(EMediaEvent::MediaOpenFailed);
	}
	if (Snap.EventMask & EventFlag_Resumed)
	{
		EventSink.ReceiveMediaEvent(EMediaEvent::PlaybackResumed);
	}
	if (Snap.EventMask & EventFlag_Suspended)
	{
		EventSink.ReceiveMediaEvent(EMediaEvent::PlaybackSuspended);
	}
	if (Snap.EventMask & EventFlag_Seeked)
	{
		EventSink.ReceiveMediaEvent(EMediaEvent::SeekCompleted);
	}
	if (Snap.EventMask & EventFlag_Ended)
	{
		EventSink.ReceiveMediaEvent(EMediaEvent::PlaybackEndReached);
	}

	LastDeliveredEventMask = Snap.EventMask;
	if (Snap.FrameSeq != LastDeliveredFrameSeq && SelectedVideoTrack != INDEX_NONE)
	{
		PullDecodedVideoFrame();
		LastDeliveredFrameSeq = Snap.FrameSeq;
	}
#endif
}

void FWasmBrowserMediaPlayer::PullDecodedVideoFrame()
{
#if PLATFORM_WASM
	if (PlayerHandle == 0 || VideoDim.X <= 0 || VideoDim.Y <= 0)
	{
		return;
	}

	const int32 EstimatedBytes = VideoDim.X * VideoDim.Y * 4;
	if (ScratchPixelBuffer.Num() < EstimatedBytes)
	{
		ScratchPixelBuffer.SetNumUninitialized(EstimatedBytes);
	}

	int32 OutWidth = 0;
	int32 OutHeight = 0;
	int32 Copied = 0;
	const int32 Handle = PlayerHandle;
	RunOnBrowserMainThreadSync([Handle, this, &OutWidth, &OutHeight, &Copied]()
	{
		Copied = WasmBrowserMedia_CopyFrameRgba(Handle, ScratchPixelBuffer.GetData(), ScratchPixelBuffer.Num(), &OutWidth, &OutHeight);
	});

	if (Copied < -1)
	{
		const int32 RequiredBytes = -Copied;
		ScratchPixelBuffer.SetNumUninitialized(RequiredBytes);
		RunOnBrowserMainThreadSync([Handle, this, &OutWidth, &OutHeight, &Copied]()
		{
			Copied = WasmBrowserMedia_CopyFrameRgba(Handle, ScratchPixelBuffer.GetData(), ScratchPixelBuffer.Num(), &OutWidth, &OutHeight);
		});
	}

	if (Copied == -1)
	{
		if (!bLoggedCorsWarning)
		{
			bLoggedCorsWarning = true;
			UE_LOG(LogWasmBrowserMedia, Warning, TEXT("Browser <video> frame copy blocked by CORS/COEP for URL: %s (serve with Access-Control-Allow-Origin and Cross-Origin-Resource-Policy: cross-origin)."), *ResolvedUrl);
		}
		return;
	}

	if (Copied > 0 && OutWidth > 0 && OutHeight > 0)
	{
		TArray<uint8> SampleBytes;
		SampleBytes.SetNumUninitialized(Copied);
		FMemory::Memcpy(SampleBytes.GetData(), ScratchPixelBuffer.GetData(), Copied);

		TSharedRef<FWasmBrowserMediaTextureSample, ESPMode::ThreadSafe> Sample = MakeShared<FWasmBrowserMediaTextureSample, ESPMode::ThreadSafe>();
		if (Sample->Initialize(MoveTemp(SampleBytes), FIntPoint(OutWidth, OutHeight), FTimespan::FromSeconds(CurrentTimeSeconds), FTimespan::FromSeconds(1.0 / 30.0)))
		{
			Samples.AddVideo(Sample);
		}
	}
#endif
}

void FWasmBrowserMediaPlayer::TickFetch(FTimespan DeltaTime, FTimespan Timecode)
{
	PollBrowserState();
}

void FWasmBrowserMediaPlayer::TickInput(FTimespan DeltaTime, FTimespan Timecode)
{
	// State polling and frame capture happen in TickFetch before render thread texture update.
}

bool FWasmBrowserMediaPlayer::CanControl(EMediaControl Control) const
{
	if (CurrentState == EMediaState::Closed || CurrentState == EMediaState::Error)
	{
		return false;
	}
	switch (Control)
	{
	case EMediaControl::Pause:
	case EMediaControl::Resume:
	case EMediaControl::Seek:
	case EMediaControl::Scrub:
		return true;
	default:
		return false;
	}
}

FTimespan FWasmBrowserMediaPlayer::GetDuration() const
{
	return FTimespan::FromSeconds(DurationSeconds);
}

float FWasmBrowserMediaPlayer::GetRate() const
{
	return PlaybackRate;
}

EMediaState FWasmBrowserMediaPlayer::GetState() const
{
	return CurrentState;
}

EMediaStatus FWasmBrowserMediaPlayer::GetStatus() const
{
	return CurrentStatus;
}

TRangeSet<float> FWasmBrowserMediaPlayer::GetSupportedRates(EMediaRateThinning Thinning) const
{
	TRangeSet<float> Rates;
	Rates.Add(TRange<float>(0.0f));
	Rates.Add(TRange<float>(0.25f, 4.0f));
	return Rates;
}

FTimespan FWasmBrowserMediaPlayer::GetTime() const
{
	return FTimespan::FromSeconds(CurrentTimeSeconds);
}

bool FWasmBrowserMediaPlayer::IsLooping() const
{
	return bLooping;
}

bool FWasmBrowserMediaPlayer::Seek(const FTimespan& Time)
{
	if (PlayerHandle == 0)
	{
		return false;
	}
	const double TargetSeconds = FMath::Max(0.0, Time.GetTotalSeconds());
	CurrentTimeSeconds = TargetSeconds;
#if PLATFORM_WASM
	const int32 Handle = PlayerHandle;
	RunOnBrowserMainThreadSync([Handle, TargetSeconds]()
	{
		WasmBrowserMedia_Seek(Handle, TargetSeconds);
	});
#endif
	return true;
}

bool FWasmBrowserMediaPlayer::SetLooping(bool Looping)
{
	bLooping = Looping;
#if PLATFORM_WASM
	if (PlayerHandle != 0)
	{
		const int32 Handle = PlayerHandle;
		RunOnBrowserMainThreadSync([Handle, Looping]()
		{
			WasmBrowserMedia_SetLooping(Handle, Looping ? 1 : 0);
		});
	}
#endif
	return true;
}

bool FWasmBrowserMediaPlayer::SetRate(float Rate)
{
	if (PlayerHandle == 0)
	{
		return false;
	}
	PlaybackRate = Rate;
#if PLATFORM_WASM
	const int32 Handle = PlayerHandle;
	const double TargetRate = static_cast<double>(Rate);
	RunOnBrowserMainThreadSync([Handle, TargetRate]()
	{
		WasmBrowserMedia_SetRate(Handle, TargetRate);
	});
#endif
	if (Rate == 0.0f && CurrentState == EMediaState::Playing)
	{
		CurrentState = EMediaState::Paused;
	}
	else if (Rate != 0.0f && CurrentState != EMediaState::Error)
	{
		CurrentState = EMediaState::Playing;
	}
	return true;
}

bool FWasmBrowserMediaPlayer::GetAudioTrackFormat(int32 TrackIndex, int32 FormatIndex, FMediaAudioTrackFormat& OutFormat) const
{
	if (!bHasAudioTrack || TrackIndex != 0 || FormatIndex != 0)
	{
		return false;
	}
	OutFormat.BitsPerSample = 16;
	OutFormat.NumChannels = 2;
	OutFormat.SampleRate = 48000;
	OutFormat.TypeName = TEXT("BrowserAudio");
	return true;
}

int32 FWasmBrowserMediaPlayer::GetNumTracks(EMediaTrackType TrackType) const
{
	if (TrackType == EMediaTrackType::Video)
	{
		return bHasVideoTrack ? 1 : 0;
	}
	if (TrackType == EMediaTrackType::Audio)
	{
		return bHasAudioTrack ? 1 : 0;
	}
	return 0;
}

int32 FWasmBrowserMediaPlayer::GetNumTrackFormats(EMediaTrackType TrackType, int32 TrackIndex) const
{
	if (TrackIndex != 0)
	{
		return 0;
	}
	return GetNumTracks(TrackType) > 0 ? 1 : 0;
}

int32 FWasmBrowserMediaPlayer::GetSelectedTrack(EMediaTrackType TrackType) const
{
	if (TrackType == EMediaTrackType::Video)
	{
		return SelectedVideoTrack;
	}
	if (TrackType == EMediaTrackType::Audio)
	{
		return SelectedAudioTrack;
	}
	return INDEX_NONE;
}

FText FWasmBrowserMediaPlayer::GetTrackDisplayName(EMediaTrackType TrackType, int32 TrackIndex) const
{
	return TrackType == EMediaTrackType::Video ? FText::FromString(TEXT("Browser Video")) : FText::FromString(TEXT("Browser Audio"));
}

int32 FWasmBrowserMediaPlayer::GetTrackFormat(EMediaTrackType TrackType, int32 TrackIndex) const
{
	return (TrackIndex == 0 && GetNumTracks(TrackType) > 0) ? 0 : INDEX_NONE;
}

FString FWasmBrowserMediaPlayer::GetTrackLanguage(EMediaTrackType TrackType, int32 TrackIndex) const
{
	return TEXT("und");
}

FString FWasmBrowserMediaPlayer::GetTrackName(EMediaTrackType TrackType, int32 TrackIndex) const
{
	return TrackType == EMediaTrackType::Video ? TEXT("Video0") : TEXT("Audio0");
}

bool FWasmBrowserMediaPlayer::GetVideoTrackFormat(int32 TrackIndex, int32 FormatIndex, FMediaVideoTrackFormat& OutFormat) const
{
	if (!bHasVideoTrack || TrackIndex != 0 || FormatIndex != 0)
	{
		return false;
	}
	OutFormat.Dim = VideoDim;
	OutFormat.FrameRate = 30.0f;
	OutFormat.FrameRates = TRange<float>(1.0f, 120.0f);
	OutFormat.TypeName = TEXT("BrowserVideoRGBA");
	return true;
}

bool FWasmBrowserMediaPlayer::SelectTrack(EMediaTrackType TrackType, int32 TrackIndex)
{
	if (TrackType == EMediaTrackType::Video)
	{
		if (TrackIndex == INDEX_NONE || (TrackIndex == 0 && bHasVideoTrack))
		{
			SelectedVideoTrack = TrackIndex;
			return true;
		}
	}
	else if (TrackType == EMediaTrackType::Audio)
	{
		if (TrackIndex == INDEX_NONE || (TrackIndex == 0 && bHasAudioTrack))
		{
			SelectedAudioTrack = TrackIndex;
			return true;
		}
	}
	return false;
}

bool FWasmBrowserMediaPlayer::SetTrackFormat(EMediaTrackType TrackType, int32 TrackIndex, int32 FormatIndex)
{
	return TrackIndex == 0 && FormatIndex == 0 && GetNumTracks(TrackType) > 0;
}
