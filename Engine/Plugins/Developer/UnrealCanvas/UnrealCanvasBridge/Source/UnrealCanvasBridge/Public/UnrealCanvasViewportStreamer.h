// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Common/TcpListener.h"
#include "Sockets.h"
#include "Containers/Ticker.h"
#include "HAL/Thread.h"
#include "MediaObjectPool.h"
#include "UnrealCanvasGBufferCapture.h"
#include "UObject/WeakObjectPtrTemplates.h"
#include "Misc/Optional.h"

#include <atomic>

class AActor;

namespace UE::UnrealCanvasBridge::ViewportStream
{
	/** A client's frame request. */
	inline constexpr uint8 RequestByte = 0x01;
	/** Hello: the client reads the camera block (flag bit6). */
	inline constexpr uint8 CameraHello = 0xC1;
	/** Hello: the client sends navigation messages once a frame carries NavigationAcceptedFlag. */
	inline constexpr uint8 NavigationHello = 0xC2;
	/** Frame flag bit7, with no block, on every frame to a client that sent NavigationHello. */
	inline constexpr uint8 NavigationAcceptedFlag = 0x80;
	/** The first byte of a navigation message. */
	inline constexpr uint8 NavigationTag = 0xD0;
	/** [tag:u8][op:u8][a:f32][b:f32][c:f32], little-endian. */
	inline constexpr int32 NavigationMessageBytes = 14;

	/**
	 * What a navigation message does to the streamed perspective viewport's camera. Look, Orbit and Pan carry the
	 * mouse's travel in pixels, right and up positive, which the streamer turns into camera motion as the editor turns
	 * its own mouse drags, under the user's viewport settings (mouse sensitivity, inverted axes, world-space vertical
	 * pan). Move, Fly and Pan distances are multiplied by the viewport's camera speed, as the editor does for its own
	 * drags and WASD flight, so one unit is one centimeter at speed 1. A streamer skips a message whose op it does not
	 * know, so an op can be added without a new hello.
	 */
	enum class ENavigationOp : uint8
	{
		/** A = right, B = up, in mouse pixels: the right-drag mouse look. Pitch is clamped as the editor clamps it. */
		Look = 1,
		/** A = forward, B = right, C = up, along the camera's axes: with only A, the wheel dolly. */
		Move = 2,
		/** A = forward along the camera's view, B = right along the horizontal (the camera's yaw alone), C = up along the
		 *  world's Z: WASD and E/Q flight, and the left-and-right-button pan. */
		Fly = 3,
		/** A = right, B = up, in mouse pixels, about a pivot C centimeters ahead, or about the editor's own orbit pivot when
		 *  C is 0: the Alt+left-drag orbit. */
		Orbit = 4,
		/** The gesture is over (A, B and C unused). Half a second without input ends it too. */
		End = 5,
		/** A = right, B = up, in mouse pixels: the middle-drag pan. */
		Pan = 6,
	};

	/**
	 * A navigation message with a value larger than this is skipped: the server refuses one too, and a client sends a
	 * few thousand at most (a fast drag in one frame), so anything larger is a bug that would fling the camera, or
	 * overflow once multiplied by the camera speed.
	 */
	inline constexpr float MaxNavigationValue = 1.0e6f;

	struct FNavigationInput
	{
		ENavigationOp Op = ENavigationOp::End;
		float A = 0.0f;
		float B = 0.0f;
		float C = 0.0f;
	};

	/**
	 * One axis of sizing a window so that the viewport inside it reaches Target pixels: the window extent to try next.
	 * PreviousWindow and PreviousViewport, the extents before the last resize (0 for none), tell how much of the
	 * window's growth reaches the viewport, since panels docked beside it take their share; without them it is all.
	 */
	UNREALCANVASBRIDGE_API int32 NextWindowExtent(int32 Target, int32 Window, int32 Viewport, int32 PreviousWindow, int32 PreviousViewport);

	/** The next average frame time, in ms, after a frame of FrameMs, as stat fps averages it (CalculateFPSTimings):
	 *  0.9 of the average and 0.1 of the frame. The first frame starts the average. */
	UNREALCANVASBRIDGE_API double NextAverageFrameMs(double AverageMs, double FrameMs);

	/** One client's side of the request channel: its hellos, whether a frame request waits, and bytes not yet read whole. */
	class FClientRequests
	{
	public:
		/** At most this many unread bytes are held; anything more waits in the socket. */
		static constexpr int32 MaxHeldBytes = 4096;

		/** How many more bytes Receive takes now. */
		UNREALCANVASBRIDGE_API int32 GetFreeBytes() const;

		/**
		 * Reads Bytes after any held ones, appending each whole navigation message to OutInputs. A request that arrives
		 * while one already waits is held, with everything after it, until the waiting one is answered. A tag byte from a
		 * client that did not send NavigationHello is skipped like any other unknown byte.
		 */
		UNREALCANVASBRIDGE_API void Receive(TConstArrayView<uint8> Bytes, TArray<FNavigationInput>& OutInputs);

		/** The frame answering the waiting request has gone out. */
		void ClearPendingRequest()
		{
			bPendingRequest = false;
		}

		bool HasPendingRequest() const
		{
			return bPendingRequest;
		}

		bool WantsCamera() const
		{
			return bWantsCamera;
		}

		bool SendsNavigation() const
		{
			return bSendsNavigation;
		}

	private:
		TArray<uint8> HeldBytes;
		bool bPendingRequest = false;
		bool bWantsCamera = false;
		bool bSendsNavigation = false;
	};
}

/**
 * Streams editor viewport frames as raw 8-bit RGBA bytes (tightly packed, row-major,
 * W*H*4 bytes per pass) over TCP to external apps. The realtime path carries NO codec
 * — encoding fires only at user-action boundaries on the consumer side. Each response
 * always carries a color block plus a flags byte gating optional auxiliary channels
 * (depth, normal, matte, annotations) and an optional annotation-metadata JSON trailer.
 *
 *   Hello:    once, right after connecting and before its first request, a client may send one byte per
 *             capability it understands: 0xC1 = the camera block (bit6), 0xC2 = it sends navigation input. A
 *             streamer skips bytes it does not know (only 0x01 is a request), so a hello byte is never 0x01, and
 *             each later capability gets its own single byte, never a length or a payload.
 *   Request:  client sends [1 byte: 0x01]
 *   Navigate: a client that sent 0xC2 and has read a frame with bit7 set may send navigation messages at any
 *             time, between requests or while one waits: [0xD0][op:u8][a:f32][b:f32][c:f32] (ENavigationOp).
 *             It must send none before it has seen bit7: a streamer without navigation skips request bytes
 *             one at a time, so a payload byte equal to 0x01 would read as a frame request.
 *   Response:
 *     [proto:u8 = 0x02]                            -- raw-RGBA wire format marker
 *     [proto_version:u8 = 2]                       -- bumps on any wire change within this proto
 *     [frame_id:u32]                               -- per-streamer counter (wraps at u32); lets consumers correlate
 *     [W:u32][H:u32][color_len:u32][color_rgba]    -- color RGBA, always present; color_len == W*H*4
 *     [flags:u8]                                   -- bitmask of optional payloads:
 *                                                     bit0 (0x01) = has_depth
 *                                                     bit1 (0x02) = has_normal
 *                                                     bit2 (0x04) = has_matte
 *                                                     bit3 (0x08) = reserved (was has_masked_color; no longer emitted)
 *                                                     bit4 (0x10) = has_annotations
 *                                                     bit5 (0x20) = has_annotation_json
 *                                                     bit6 (0x40) = has_camera (only to a client that sent 0xC1)
 *                                                     bit7 (0x80) = navigation accepted, no block (only to a
 *                                                                   client that sent 0xC2)
 *     if flags & 0x01:
 *       [depth_w:u32][depth_h:u32][depth_len:u32][depth_rgba]
 *     if flags & 0x02:
 *       [normal_w:u32][normal_h:u32][normal_len:u32][normal_rgba]
 *     if flags & 0x04:
 *       [matte_w:u32][matte_h:u32][matte_len:u32][matte_rgba]
 *     if flags & 0x10:
 *       [annotations_w:u32][annotations_h:u32][annotations_len:u32][annotations_rgba]
 *     if flags & 0x20:
 *       [annotation_json_len:u32][annotation_json_utf8]   -- length-prefixed UTF-8, NOT an image pass
 *     if flags & 0x40:
 *       [camera_len:u32][camera_payload]                  -- the camera of the view that rendered this frame
 *
 * Camera payload v1: f64 loc_x, loc_y, loc_z (cm); f64 pitch, yaw, roll (degrees); f64 fov_h (horizontal
 * degrees, 0 when orthographic); u8 projection (0 perspective, 1 orthographic); f64 ortho_width (cm, 0 when
 * perspective); [level_len:u16][level_utf8] (the editor world's package path); [platform_len:u16][platform_utf8]
 * (the editor's active preview platform, empty for none); u32 view_width, u32 view_height (the view's size in
 * pixels, which the frame is unless the stream scaled it down to fit its width and height); f32 editor_fps (the
 * editor's own frame rate, averaged as stat fps averages it, 0 until known: the rate a reader of the shared frames
 * sees, whatever rate the stream captures at). A string longer than
 * 1024 bytes goes out empty. Later versions only append fields, and readers skip what they do not know by camera_len. The block goes only to a
 * client that sent the 0xC1 hello, because a reader that does not know bit6 desyncs on it.
 *
 * Navigation moves the perspective viewport the stream captures through the editor's own camera path, on the game
 * thread, so a piloted actor follows it as it follows the editor's mouse and keyboard, and the viewport redraws even
 * when it is not realtime. A gesture ends with the End op or a pause; for a piloted actor its start and end are
 * broadcast as the editor broadcasts a piloted camera move.
 *
 * Every image pass body is uniformly RGBA byte-ordered. The color pass is written RGBA on
 * the GPU (ColorCopy compute shader), so no consumer-side channel swap is needed.
 *
 * Clients must consume the complete response (proto bytes + frame_id + color block
 * + flags + any optional payloads) before sending another request, otherwise the
 * stream falls out of sync.
 *
 * Depth        R=G=B=depth (near=0, far=255, normalized per-frame), A=255.
 * Normal       R=NX, G=NY, B=NZ (WorldNormal XYZ remapped from [-1,1] to [0,255]), A=255.
 * Matte        R=G=B=mask (white where the pixel's stencil ID is in a visible
 *              annotation group, black elsewhere), A=255.
 * Annotations  Color with the annotation overlay (annotation meshes + stencil matte)
 *              composited on top — a ready-to-display annotated-color image, opaque
 *              (A=255), matching the offline/MRG path. NOT a separable transparent
 *              overlay: consumers display it directly, no client-side compositing.
 * AnnotationJson  UTF-8 JSON sidecar for the visible annotations (prompt, screen rect,
 *              group, …); drives the WebUI feedback pins. Length-prefixed, not an image pass.
 *
 * Singleton — start/stop via MCP tools (StartViewportStream / StopViewportStream).
 */
class UNREALCANVASBRIDGE_API FUnrealCanvasViewportStreamer
{
public:
	static FUnrealCanvasViewportStreamer& Get();

	/** Start the TCP server and begin capturing viewport frames.
	 *  Frames are the viewport's size, scaled down to fit Width x Height when it is larger.
	 *  bColor/bDepth/bNormal/bStencil gate GBuffer capture via Scene View Extension; set false to save GPU work.
	 *  bSharedMemory also publishes the color frames as SharedMemoryMedia textures (GetSharedMemoryName).
	 *  bExactSize, in an editor that renders offscreen, resizes the viewport's window over the next frames until the
	 *  viewport is Width x Height, so frames need no scaling, and again whenever something else resizes it while the
	 *  stream lasts (SizesViewport). A window someone can see is never resized. */
	bool Start(int32 Port = 9880, int32 Width = 512, int32 Height = 512,
	           int32 TargetFps = 30,
	           bool bColor = true, bool bDepth = true, bool bNormal = true, bool bStencil = false,
	           bool bSharedMemory = false, bool bExactSize = false);

	/** Whether this stream sizes the viewport to its width and height: Start's bExactSize, in an editor that renders
	 *  offscreen. */
	bool SizesViewport() const
	{
		return bSizesViewport;
	}

	/** The SharedMemoryMedia unique name the color frames are published under, empty when they are not. */
	FString GetSharedMemoryName() const;

	/** Why the last Start() failed, such as its port being in use by another editor's stream; empty after one that
	 *  succeeded. On Windows the port is never shared: a second editor asking for it fails to start. */
	const FString& GetStartError() const
	{
		return StartError;
	}

	/** Update the stencil color map used by the compute shaders (thread-safe). */
	void SetStencilColorMap(const TArray<FUnrealCanvasStencilColorEntry>& InColorMap);

	void SetCaptureAnnotations(bool bEnable);

	void SetShowAnnotationsInViewport(bool bEnable);

	void SetAnnotationRenderMode(bool bFill, float EdgeThickness);

	void GetAnnotationJson(TArray<uint8>& OutJson);

	/** Depth-normalize cutoffs in world cm. 0 = unset → falls back to frame min/max. */
	void SetDepthRange(float InNearCm, float InFarCm);

	/** Depth-normalize encoding: 0=NDC, 1=Metric, 2=Hilbert (Vision Banana RGB). */
	void SetDepthEncoding(uint8 InEncoding);

	/** Where in the post-processing chain color (and the annotation AOV) is
	 *  captured. 0=PrePostProcess (linear HDR, no AA, sRGB-encoded on capture);
	 *  1=PostTonemap (after TSR/TAA); 2=PostFinal (after FXAA/SMAA). Falls back
	 *  to pre-postprocess if the chosen post-PP pass isn't enabled in the project. */
	void SetCaptureStage(uint8 InStage);

	/** Stop the server, disconnect all clients, and release the GBuffer capture extension. */
	void Stop();

	/** Captures Fps frames a second from now on, 1 to 120, without restarting the stream; the shared frames
	 *  (GetSharedMemoryName) stay at the editor's rate. False when nothing streams. Game thread. */
	bool SetFrameRate(int32 Fps);

	int32 GetFrameRate() const
	{
		return TargetFps;
	}

	bool IsStreaming() const
	{
		return bStreaming;
	}
	int32 GetPort() const
	{
		return ServerPort;
	}

private:
	FUnrealCanvasViewportStreamer() = default;
	~FUnrealCanvasViewportStreamer();

	// Non-copyable
	FUnrealCanvasViewportStreamer(const FUnrealCanvasViewportStreamer&) = delete;
	FUnrealCanvasViewportStreamer& operator=(const FUnrealCanvasViewportStreamer&) = delete;

	/** Pick the perspective viewport to capture: prefer the active level-editor
	 *  viewport (GCurrentLevelEditingViewportClient, the one the user is piloting)
	 *  so the stream follows it; fall back to the first perspective viewport with a
	 *  valid FViewport. Returns nullptr if none qualifies. Selection only — callers
	 *  own any realtime poke / target-clear side effects. */
	static class FLevelEditorViewportClient* PickPerspectiveViewportClient();

	/** Called by the ticker each frame on the game thread. */
	bool Tick(float DeltaTime);

	/** TCP listener callback when a new client connects. */
	bool OnClientConnected(FSocket* ClientSocket, const FIPv4Endpoint& Endpoint);

	/** Process pending client requests and send frames. Runs on the stream worker. */
	void ServiceClients();

	/** Stream worker thread body: paces capture to TargetFps and services clients,
	 *  keeping the per-frame destripe + socket send off the game thread. */
	void StreamWorkerLoop();

	/** Capture the viewport into a pooled FStreamFrame, published via LatestFrame.
	 *  No codec — raw RGBA from GPU readback through to the TCP wire. */
	bool CaptureAndEncode();

	/** Restore the throttle / idle CVar overrides Start() applied. Idempotent. */
	void RestoreThrottleSettings();

	/** Re-read the editor world's package path and the preview platform for the camera block. Game thread. */
	void RefreshCameraSceneInfo();

	/** Stop(), except that a restart which shares the frames again leaves the shared output running
	 *  (bStopSharing false), so its receivers keep their textures. */
	void StopStreaming(bool bStopSharing);

	/** Applies the navigation input the stream worker has read to ViewportClient, the viewport the stream captures,
	 *  or drops it when there is none. Game thread. */
	void ApplyPendingNavigation(class FLevelEditorViewportClient* ViewportClient);

	/** Starts a navigation gesture on ViewportClient, unless one is under way. Game thread. */
	void BeginNavigation(class FLevelEditorViewportClient& ViewportClient);

	/** Ends the navigation gesture under way, if any. Game thread. */
	void EndNavigation();

	/** Resizes ViewportClient's window one step toward ViewportSizeTarget, once the last step has reached the
	 *  viewport. A round that cannot reach it leaves the viewport as it is until something else changes its size.
	 *  Game thread. */
	void UpdateViewportSize(class FLevelEditorViewportClient* ViewportClient);

	/** Ticks ViewportClient and draws it at the stream's rate, as the editor does a viewport someone can see, while
	 *  the editor skips it: behind another tab, or in a minimized or offscreen editor. Game thread. */
	void UpdateHiddenViewport(class FLevelEditorViewportClient& ViewportClient, float DeltaTime, double NowSeconds);

	bool bStreaming        = false;
	// Viewport we called SetRealtime(true) on; null if the viewport was already realtime.
	// Stored so Stop() restores exactly that viewport, not whichever happens to be first.
	class FLevelEditorViewportClient* ForcedRealtimeVC = nullptr;
	int32 ServerPort  = 9880;
	int32 TargetWidth = 512;
	int32 TargetHeight = 512;
	int32 TargetFps   = 30;
	// The camera block's level and platform strings, encoded on the game thread (RefreshCameraSceneInfo) and
	// copied into each frame by the worker. The FNames are game-thread only.
	FCriticalSection CameraSceneInfoMutex;
	TArray<uint8> CameraSceneInfo;
	FName CameraSceneLevel;
	FName CameraScenePlatform;
	bool bCameraSceneInfoSet = false;
	// Read by the stream worker; set on the game thread by Start and SetFrameRate.
	std::atomic<double> MinFrameInterval{1.0 / 30.0};
	// Capture-pacing clock, owned solely by the stream worker (StreamWorkerLoop).
	double LastCaptureTime  = 0.0;

	// The camera block's editor_fps: averaged on the game thread (Tick), read by the stream worker.
	std::atomic<float> EditorFrameRate{0.0f};
	double AverageFrameMs = 0.0;
	double LastTickSeconds = 0.0;

	// Game thread: whether UpdateHiddenViewport draws the viewport because the editor does not, and when it next does.
	bool bDrawingHiddenViewport = false;
	double NextHiddenDrawSeconds = 0.0;

	// Number of connected clients — written from FTcpListener's runnable thread
	// (OnClientConnected) and the stream worker (ServiceClients); read by the worker.
	std::atomic<int32> ClientCount{0};

	struct FStreamClient
	{
		FSocket* Socket         = nullptr;
		// Its hellos, its waiting request and its navigation input, read on the stream worker.
		UE::UnrealCanvasBridge::ViewportStream::FClientRequests Requests;
		// Frame-ID skip: ServiceClients holds the request until LatestFrameId
		// advances, so each client gets each frame once (long-poll, no dup pulls).
		uint32 LastSentFrameId  = 0;
		bool bHasSentFrame      = false;
	};

	TUniquePtr<FTcpListener> Listener;
	// The listener's socket (CreateListenSocket: without address reuse on Windows); owned here, destroyed after Listener.
	FSocket* ListenSocket = nullptr;
	FString StartError;
	TArray<FStreamClient> Clients;
	FCriticalSection ClientsMutex;
	FTSTicker::FDelegateHandle TickerHandle;

	// Navigation input read by the stream worker, waiting for Tick to apply it on the game thread.
	FCriticalSection NavigationMutex;
	TArray<UE::UnrealCanvasBridge::ViewportStream::FNavigationInput> PendingNavigation;

	// Game thread: Start's bExactSize in an offscreen editor and the viewport size it holds; the current round's
	// resizes, with the window and viewport extents measured at the last one; and the viewport size a round gave up at.
	bool bSizesViewport = false;
	FIntPoint ViewportSizeTarget = FIntPoint::ZeroValue;
	FIntPoint SizingWindow = FIntPoint::ZeroValue;
	FIntPoint SizingViewport = FIntPoint::ZeroValue;
	int32 SizingSteps = 0;
	double SizingStepTime = 0.0;
	TOptional<FIntPoint> SizingGaveUpAt;

	// Game thread: the navigation gesture under way, when its last input was applied, and the actor it pilots.
	bool bNavigating = false;
	double LastNavigationTime = 0.0;
	TWeakObjectPtr<AActor> NavigationPilot;

	// Stream worker: runs capture (destripe) + client servicing off the game thread,
	// so the editor tick pays neither the per-frame memcpy nor the socket send.
	// bWorkerRun gates the loop; Stop() clears it and joins before teardown.
	std::atomic<bool> bWorkerRun{false};
	FThread StreamWorker;

	// Background-throttle settings saved on Start, restored on Stop. Streaming overrides
	// them so frames keep flowing even when the editor window is unfocused or the user
	// is interacting with menus/panels.
	bool bSavedThrottleCPUWhenNotForeground   = false;
	bool bSavedSlateAllowThrottling           = false;  // from CVar Slate.bAllowThrottling
	bool bSavedSettingsAllowSlateThrottling   = false;  // from UEditorPerformanceSettings::bAllowSlateThrottling
	bool bThrottleSettingsModified            = false;

	// t.IdleWhenNotForeground forced to 0 during streaming; sink enforces.
	int32             SavedIdleWhenNotForeground = 1;  // CVar default
	FDelegateHandle   IdleCVarSinkHandle;
	// Atomic so concurrent off-GT sink fires (non-GT Set callers) can't double-log.
	std::atomic<bool> bIdleSinkLoggedOnce       {false};

	// One assembled frame. Raw 8-bit RGBA, tightly packed, len == W*H*4 per pass.
	// Pooled + reused (TMediaObjectPool) to avoid per-frame allocation; immutable
	// once published, shared by ref-count across clients.
	struct FStreamFrame : public IMediaPoolable
	{
		uint32 FrameId = 0; // wraps at u32 (~4.5 years at 30 fps); lets consumers correlate
		TArray<uint8> Color;       int32 ColorW = 0,  ColorH = 0;
		TArray<uint8> Depth;       int32 DepthW = 0,  DepthH = 0;
		TArray<uint8> Normal;      int32 NormalW = 0, NormalH = 0;
		TArray<uint8> Matte;       int32 MatteW = 0,  MatteH = 0;
		TArray<uint8> Annotation;  int32 AnnotationW = 0, AnnotationH = 0;
		TArray<uint8> AnnotationJson;
		// The camera block's payload, empty when the frame carries none.
		TArray<uint8> CameraPayload;

		// Reset content (keep capacity) on reuse so a not-ready pass ships empty,
		// not the pooled frame's previous pixels.
		virtual void InitializePoolable() override
		{
			FrameId = 0;
			Color.Reset();       ColorW = ColorH = 0;
			Depth.Reset();       DepthW = DepthH = 0;
			Normal.Reset();      NormalW = NormalH = 0;
			Matte.Reset();       MatteW = MatteH = 0;
			Annotation.Reset();  AnnotationW = AnnotationH = 0;
			AnnotationJson.Reset();
			CameraPayload.Reset();
		}
	};

	// Reusable frame pool — recycles FStreamFrame + its pass buffers across frames.
	// AcquireShared hands out a ref-counted frame that returns to the pool on last
	// release (its deleter holds a weak ref to pool storage, so no lifetime hazard).
	TMediaObjectPool<FStreamFrame> FramePool;

	// FrameMutex guards ONLY the pointer swap: CaptureAndEncode swaps a new frame
	// in; ServiceClients copies the pointer out and sends UNLOCKED, so a slow send
	// never blocks the next capture.
	FCriticalSection FrameMutex;
	TSharedPtr<FStreamFrame, ESPMode::ThreadSafe> LatestFrame;
	uint32 LatestFrameId = 0; // ++ under FrameMutex on publish

	/** Publishes the color frames on the GPU, while a stream asked for it. */
	TSharedPtr<class FUnrealCanvasViewportSharedOutput, ESPMode::ThreadSafe> SharedOutput;
};
