// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "SceneViewExtension.h"
#include "HAL/CriticalSection.h"
#include "Misc/ScopeLock.h"
#include "RendererInterface.h"
#include "UnrealCanvasProxyTypes.h"
#include <atomic>

enum class EUnrealCanvasCaptureStage : uint8
{
	PrePostProcess = 0,
	PostTonemap    = 1,
	PostFinal      = 2,
};

struct FUnrealCanvasStencilColorEntry
{
	uint8 StencilId = 0;
	uint8 R = 0, G = 0, B = 0;
	bool  bVisible = true;
	bool  bAlwaysOnTop = false;
	float Opacity = 0.6f;
};

/** The camera of the view that rendered a captured frame. */
struct FUnrealCanvasViewCamera
{
	/** World location in cm. */
	FVector Location = FVector::ZeroVector;
	FRotator Rotation = FRotator::ZeroRotator;
	/** Horizontal field of view in degrees; 0 for an orthographic view. */
	double HorizontalFovDegrees = 0.0;
	/** Orthographic view width in cm; 0 for a perspective view. */
	double OrthoWidth = 0.0;
	bool bOrthographic = false;
	/** The view's size in pixels, before the capture scales it down to its target dimensions. */
	FIntPoint ViewSize = FIntPoint::ZeroValue;
};

class FRHIGPUTextureReadback;
class FRHIGPUBufferReadback;
class FViewport;
class FRenderTarget;
struct FPostProcessingInputs;

class UNREALCANVASANNOTATIONSCAPTURE_API FUnrealCanvasGBufferCapture : public FSceneViewExtensionBase
{
public:
	FUnrealCanvasGBufferCapture(const FAutoRegister& AutoRegister);
	virtual ~FUnrealCanvasGBufferCapture();

	FUnrealCanvasGBufferCapture(const FUnrealCanvasGBufferCapture&)            = delete;
	FUnrealCanvasGBufferCapture& operator=(const FUnrealCanvasGBufferCapture&) = delete;
	FUnrealCanvasGBufferCapture(FUnrealCanvasGBufferCapture&&)                 = delete;
	FUnrealCanvasGBufferCapture& operator=(FUnrealCanvasGBufferCapture&&)      = delete;

	static constexpr int32 SvePriority = MIN_int32 + 100;
	virtual int32 GetPriority() const override { return SvePriority; }

	virtual void SetupViewFamily(FSceneViewFamily& InViewFamily) override;
	virtual void SetupView(FSceneViewFamily& InViewFamily, FSceneView& InView) override
	{
	}
	virtual void BeginRenderViewFamily(FSceneViewFamily& InViewFamily) override;
	virtual void PreRenderViewFamily_RenderThread(FRDGBuilder& GraphBuilder, FSceneViewFamily& InViewFamily) override;
	virtual void PreRenderView_RenderThread(FRDGBuilder& GraphBuilder, FSceneView& InView) override;
	virtual void PostRenderBasePassDeferred_RenderThread(FRDGBuilder& GraphBuilder, FSceneView& InView, const FRenderTargetBindingSlots& RenderTargets, TRDGUniformBufferRef<FSceneTextureUniformParameters> SceneTextures) override;
	virtual void PrePostProcessPass_RenderThread(FRDGBuilder& GraphBuilder, const FSceneView& InView, const FPostProcessingInputs& Inputs) override;
	virtual void SubscribeToPostProcessingPass(EPostProcessingPass Pass, const FSceneView& InView, FPostProcessingPassDelegateArray& InOutPassCallbacks, bool bIsPassEnabled) override;
	virtual void PostRenderViewFamily_RenderThread(FRDGBuilder& GraphBuilder, FSceneViewFamily& InViewFamily) override;

	// Discards the pass's stale readback on an off->on edge. Not SetCaptureStencilIds: its readback is a buffer, covered only by RequestFreshCapture.
	void SetCaptureColor(bool bEnable)
	{
		if (bEnable && !bCaptureColor.exchange(true, std::memory_order_relaxed))
		{
			RequestPassDiscard(bDiscardColorPending);
		}
		bCaptureColor.store(bEnable, std::memory_order_relaxed);
	}
	void SetCaptureDepth(bool bEnable)
	{
		if (bEnable && !bCaptureDepth.exchange(true, std::memory_order_relaxed))
		{
			RequestPassDiscard(bDiscardDepthPending);
		}
		bCaptureDepth.store(bEnable, std::memory_order_relaxed);
	}
	void SetCaptureNormal(bool bEnable)
	{
		if (bEnable && !bCaptureNormal.exchange(true, std::memory_order_relaxed))
		{
			RequestPassDiscard(bDiscardNormalPending);
		}
		bCaptureNormal.store(bEnable, std::memory_order_relaxed);
	}
	void SetCaptureStencil(bool bEnable)
	{
		if (bEnable && !bCaptureStencil.exchange(true, std::memory_order_relaxed))
		{
			RequestPassDiscard(bDiscardMattePending);
		}
		bCaptureStencil.store(bEnable, std::memory_order_relaxed);
	}

	void SetCaptureStencilIds(bool bEnable)
	{
		bCaptureStencilIds.store(bEnable, std::memory_order_relaxed);
	}

	void SetInitialized(bool bValue)
	{
		bInitialized.store(bValue, std::memory_order_release);
	}

	/** Raise a pass's discard flag; only the render thread may destroy the readback itself. */
	static void RequestPassDiscard(std::atomic<bool>& bDiscardPending)
	{
		bDiscardPending.store(true, std::memory_order_release);
	}

	/** Drop every carried-over readback; the per-setter discards need a gate edge that never comes while the overlay holds a ref. */
	void RequestFreshCapture()
	{
		// Flags first: the drain sites bail on a pending discard, so that half closes the race.
		RequestPassDiscard(bDiscardColorPending);
		RequestPassDiscard(bDiscardDepthPending);
		RequestPassDiscard(bDiscardNormalPending);
		RequestPassDiscard(bDiscardMattePending);
		RequestPassDiscard(bDiscardAnnotationPending);
		RequestPassDiscard(bDiscardStencilPresencePending);

		DropPendingRaw(ColorRawMutex,      bColorRawPending,      PendingColorRaw);
		DropPendingRaw(DepthRawMutex,      bDepthRawPending,      PendingDepthRaw);
		DropPendingRaw(NormalRawMutex,     bNormalRawPending,     PendingNormalRaw);
		DropPendingRaw(MatteRawMutex,      bMatteRawPending,      PendingMatteRaw);
		DropPendingRaw(AnnotationRawMutex, bAnnotationRawPending, PendingAnnotationRaw);
		{
			// StencilPresenceReadback would repopulate these next frame; hence its own flag above.
			FScopeLock Lock(&VisibleIdsMutex);
			VisibleStencilIds.Reset();
		}
	}

	/** Drop one AOV's drained-but-unconsumed pixels, under the mutex ConsumePending takes. */
	static void DropPendingRaw(FCriticalSection& Mutex, std::atomic<bool>& bPending, TArray<uint8>& Raw)
	{
		FScopeLock Lock(&Mutex);
		bPending.store(false, std::memory_order_release);
		Raw.Reset();
	}

	void GetVisibleStencilIds(TArray<uint8>& Out);

	void SetCaptureProxies(bool bEnable)
	{
		bCaptureProxies.store(bEnable, std::memory_order_relaxed);
	}

	void SetProxyInstances(const TArray<FUnrealCanvasProxyInstance>& In);

	void SetCaptureAnnotations(bool bEnable)
	{
		if (bEnable && !bCaptureAnnotations.exchange(true, std::memory_order_relaxed))
		{
			RequestPassDiscard(bDiscardAnnotationPending);
		}
		bCaptureAnnotations.store(bEnable, std::memory_order_relaxed);
	}

	void SetShowAnnotationsInViewport(bool bEnable)
	{
		bShowAnnotationsInViewport.store(bEnable, std::memory_order_relaxed);
	}

	void SetStencilColorMap(const TArray<FUnrealCanvasStencilColorEntry>& InColorMap);

	void SetAnnotationColorMap(const TArray<FUnrealCanvasStencilColorEntry>& InColorMap);

	void SetDepthRange(float InNearCm, float InFarCm)
	{
		NearDepthCm.store(FMath::Max(0.0f, InNearCm), std::memory_order_relaxed);
		FarDepthCm.store (FMath::Max(0.0f, InFarCm),  std::memory_order_relaxed);
	}
	void SetDepthEncoding(uint8 InEncoding)
	{
		DepthEncoding.store(InEncoding, std::memory_order_relaxed);
	}
	void SetCaptureStage(EUnrealCanvasCaptureStage InStage)
	{
		CaptureStage.store(static_cast<uint8>(InStage), std::memory_order_relaxed);
	}
	void SetTargetViewport(FViewport* Viewport)
	{
		TargetViewport.store(Viewport, std::memory_order_relaxed);
	}
	void SetTargetDimensions(int32 Width, int32 Height)
	{
		TargetCaptureW.store(Width, std::memory_order_relaxed);
		TargetCaptureH.store(Height, std::memory_order_relaxed);
	}
	/** Viewports that show the annotation overlay; only TargetViewport is captured. */
	void SetOverlayViewports(const TArray<FViewport*>& Viewports)
	{
		FScopeLock Lock(&OverlayViewportsMutex);
		OverlayViewports = Viewports;
	}

	/** Receives each frame's color capture on the render thread: the PF_R8G8B8A8 texture the color readback
	 *  copies, at the capture size. Lets a consumer use the frame on the GPU instead of waiting for the readback. */
	using FColorSink = TFunction<void(FRDGBuilder&, FRDGTextureRef)>;

	/** One sink at a time, null for none. A frame already on the render thread may still reach the old sink. */
	void SetColorSink(TSharedPtr<FColorSink, ESPMode::ThreadSafe> InSink)
	{
		FScopeLock Lock(&ColorSinkMutex);
		ColorSink = MoveTemp(InSink);
	}

	/** Scale a display-res size down to the target capture cap (TargetCaptureW/H), preserving aspect
	 *  and snapping to even dimensions. Returns DisplaySize unchanged when no cap is set or it fits. */
	FIntPoint ComputeCaptureSize(FIntPoint DisplaySize) const;

	static void SetOfflineCaptureEnabled(bool bEnable);
	static bool IsOfflineCaptureEnabled();

	static bool TryConsumeOfflineAnnotation(TArray<FColor>& OutColor, FIntPoint& OutSize);

	/** Matte counterpart of TryConsumeOfflineAnnotation -- group colours on black for the MRG render. */
	static bool TryConsumeOfflineMatte(TArray<FColor>& OutColor, FIntPoint& OutSize);

	static void ReleaseOfflineStatics();

	virtual bool IsActiveThisFrame_Internal(const FSceneViewExtensionContext& Context) const override;

	/** Per-AOV consumers: destripe the channel's cached readback into OutRgba (false until a frame is cached). */
	bool TryConsumeColor(TArray<uint8>& OutRgba, int32& OutWidth, int32& OutHeight, int32 TargetW, int32 TargetH);
	bool TryConsumeDepth(TArray<uint8>& OutRgba, int32& OutWidth, int32& OutHeight);
	bool TryConsumeNormal(TArray<uint8>& OutRgba, int32& OutWidth, int32& OutHeight);
	bool TryConsumeMatte(TArray<uint8>& OutRgba, int32& OutWidth, int32& OutHeight);
	bool TryConsumeAnnotation(TArray<uint8>& OutRgba, int32& OutWidth, int32& OutHeight);

	/** The camera of the view that rendered the color frame TryConsumeColor last handed out; false before the first. */
	bool TryGetConsumedColorCamera(FUnrealCanvasViewCamera& OutCamera);

private:
	bool ShouldProcessView(const FSceneView& InView);

	/** True for a view that only gets the viewport overlay: not captured, but in OverlayViewports. */
	bool IsOverlayOnlyView(const FSceneView& InView) const;
	bool IsOverlayViewport(const FRenderTarget* RenderTarget) const;

	/** Honour any RequestPassDiscard raised since the last frame. Render thread only. */
	void ApplyPendingPassDiscards_RenderThread();

	/** Discard one pass: drop the readback, then clear the state that would republish its pixels. */
	static void DiscardPass_RenderThread(
		std::atomic<bool>& bDiscardPending,
		TUniquePtr<FRHIGPUTextureReadback>& Readback,
		std::atomic<FIntPoint>& SrcDims,
		std::atomic<bool>& bRawPending,
		FCriticalSection& RawMutex,
		TArray<uint8>& PendingRaw);

	// Raised by the SetCapture* gates on an off->on edge; consumed on the render thread.
	std::atomic<bool> bDiscardColorPending{false};
	std::atomic<bool> bDiscardDepthPending{false};
	std::atomic<bool> bDiscardNormalPending{false};
	std::atomic<bool> bDiscardMattePending{false};
	std::atomic<bool> bDiscardAnnotationPending{false};
	std::atomic<bool> bDiscardStencilPresencePending{false};

	/** The cameras that travel with the color frames, so each frame is handed out with the camera that rendered it. */
	struct FColorFrameCameras
	{
		/** The frame ColorReadback holds. Render thread only. */
		FUnrealCanvasViewCamera Enqueued;
		/** The frame in PendingColorRaw, and the last frame consumed. Under ColorRawMutex. */
		FUnrealCanvasViewCamera Pending;
		FUnrealCanvasViewCamera Consumed;
		bool bHasConsumed = false;
	};

	/** Color AOV: drain the previous frame's cache, then enqueue this frame's copy, recording InView's camera with it. */
	bool EnqueueColorReadback(class FRDGBuilder& GraphBuilder, const FSceneView& InView, class FRDGTexture* CaptureTex, FIntPoint CaptureSize);
	/** Hands the frame's color capture to the color sink, once per frame. */
	void SendColorToSink_RenderThread(class FRDGBuilder& GraphBuilder, class FRDGTexture* CaptureTex);

	// Shared per-AOV readback helpers (per-channel state passed by reference).
	/** Destripes the channel's cached readback into a tight RGBA buffer for the caller. Cameras, when given, move Pending to Consumed with the pixels. */
	bool ConsumePending(std::atomic<bool>& bGate, std::atomic<bool>& bPending, FCriticalSection& Mutex, TArray<uint8>& Scratch, TArray<uint8>& PendingRaw, int32& PendingWidth, int32& PendingHeight, int32& PendingRowPitch, TArray<uint8>& OutRgba, int32& OutWidth, int32& OutHeight, FColorFrameCameras* Cameras = nullptr);
	/** Copies the last completed GPU readback into the CPU cache (PendingRaw), ready to consume. Cameras, when given, move Enqueued to Pending with the pixels. */
	bool DrainReadback(TUniquePtr<FRHIGPUTextureReadback>& Readback, std::atomic<FIntPoint>& SrcDims, std::atomic<bool>& bPending, FCriticalSection& Mutex, TArray<uint8>& PendingRaw, int32& PendingWidth, int32& PendingHeight, int32& PendingRowPitch, const std::atomic<bool>& bDiscardPending, FColorFrameCameras* Cameras = nullptr);
	/** Enqueues a GPU copy of this frame's AOV into its readback (reallocates on a size change). */
	void EnsureReadbackAndEnqueue(class FRDGBuilder& GraphBuilder, TUniquePtr<FRHIGPUTextureReadback>& Readback, std::atomic<FIntPoint>& SrcDims, FIntPoint Size, const TCHAR* ReadbackName, class FRDGTexture* SrcTex);

	/** MRG/offline one-shot: enqueue the annotation AOV into the file-static readback. */
	bool EnqueueOfflineAnnotationReadback(class FRDGBuilder& GraphBuilder, class FRDGTexture* AnnTex, FIntPoint Size);

	/** MRG/offline one-shot: same, for the matte AOV. */
	bool EnqueueOfflineMatteReadback(class FRDGBuilder& GraphBuilder, class FRDGTexture* MatteTex, FIntPoint Size);

	/** Builds the matte. Shared by the live and offline paths so both emit identical bytes. */
	class FRDGTexture* BuildMatteTexture_RenderThread(class FRDGBuilder& GraphBuilder, const FSceneView& InView, TRDGUniformBufferRef<class FSceneTextureUniformParameters> SceneTextures, class FRDGTexture* SceneDepthTex, FIntRect SceneDepthRect, FIntPoint Size);

	bool RenderAnnotationMeshes_RenderThread(class FRDGBuilder& GraphBuilder, const FSceneView& InView, class FRDGTexture* AnnTarget, class FRDGTexture* SceneDepthTex, FIntRect SceneDepthRect, FIntPoint Size, bool bCompositeOver, bool bMatteMode = false);

	bool RenderAnnotationStencilOverlay_RenderThread(class FRDGBuilder& GraphBuilder, const FSceneView& InView, TRDGUniformBufferRef<class FSceneTextureUniformParameters> SceneTextures, class FRDGTexture* DstTarget, FIntPoint Size);

	/** Annotation AOV: drain the previous frame's cache, then enqueue this frame's copy. */
	bool EnqueueAnnotationReadback(class FRDGBuilder& GraphBuilder, class FRDGTexture* AnnTex, FIntPoint Size);

	struct FScreenPassTexture AfterTonemapPass_RenderThread(class FRDGBuilder& GraphBuilder, const FSceneView& View, const struct FPostProcessMaterialInputs& Inputs);
	struct FScreenPassTexture AfterFinalPass_RenderThread  (class FRDGBuilder& GraphBuilder, const FSceneView& View, const struct FPostProcessMaterialInputs& Inputs);
	struct FScreenPassTexture CaptureAtPostProcessStage_RenderThread(class FRDGBuilder& GraphBuilder, const FSceneView& View, const struct FPostProcessMaterialInputs& Inputs, EUnrealCanvasCaptureStage Stage);

	/** Draw the overlay onto Passthrough; SceneColor is the pass input, read when Passthrough is the override output. */
	void CompositeViewportOverlay_RenderThread(class FRDGBuilder& GraphBuilder, const FSceneView& View, const struct FPostProcessMaterialInputs& Inputs, const struct FScreenPassTexture& SceneColor, struct FScreenPassTexture& Passthrough, bool bDirectTarget);

	bool EmitStencilOutputs_RenderThread(
		class FRDGBuilder& GraphBuilder,
		const FSceneView& InView,
		FIntPoint CaptureSize,
		TRDGUniformBufferRef<class FSceneTextureUniformParameters> SceneTextures);

	TUniquePtr<FRHIGPUTextureReadback> ColorReadback;
	TUniquePtr<FRHIGPUTextureReadback> DepthReadback;
	TUniquePtr<FRHIGPUTextureReadback> NormalReadback;
	TUniquePtr<FRHIGPUTextureReadback> MatteReadback;
	TUniquePtr<FRHIGPUTextureReadback> AnnotationReadback;

	std::atomic<bool>      bInitialized{false};
	std::atomic<bool>      bCaptureColor{true};
	std::atomic<bool>      bCaptureDepth{false};
	std::atomic<bool>      bCaptureNormal{false};
	std::atomic<bool>      bCaptureStencil{false};
	std::atomic<bool>      bCaptureStencilIds{false};
	std::atomic<bool>      bCaptureAnnotations{true};
	std::atomic<bool>      bShowAnnotationsInViewport{false};
	std::atomic<FViewport*> TargetViewport{nullptr};

	mutable FCriticalSection OverlayViewportsMutex;
	TArray<FViewport*>       OverlayViewports;

	TUniquePtr<FRHIGPUBufferReadback> StencilPresenceReadback;
	FCriticalSection VisibleIdsMutex;
	TArray<uint8>    VisibleStencilIds;

	std::atomic<bool> bCaptureProxies{false};
	FCriticalSection  ProxyMutex;
	TArray<FUnrealCanvasProxyInstance> ProxyInstances;

	std::atomic<bool> bHasAnnotationOverlay{false};

	std::atomic<int32> TargetCaptureW{0};
	std::atomic<int32> TargetCaptureH{0};

	std::atomic<FIntPoint> ColorSrcDims{FIntPoint(0, 0)};
	std::atomic<FIntPoint> DepthSrcDims{FIntPoint(0, 0)};
	std::atomic<FIntPoint> NormalSrcDims{FIntPoint(0, 0)};
	std::atomic<FIntPoint> MatteSrcDims{FIntPoint(0, 0)};
	std::atomic<FIntPoint> AnnotationSrcDims{FIntPoint(0, 0)};

	FCriticalSection  ColorMapMutex;
	TArray<FUnrealCanvasStencilColorEntry> StencilColorMap;
	TArray<FUnrealCanvasStencilColorEntry> AnnotationColorMap;

	// Per-AOV CPU cache: the last readback drained off the GPU (raw, still row-pitch-strided) awaiting consume.
	TArray<uint8>     PendingColorRaw;
	int32             PendingColorW        = 0;
	int32             PendingColorH        = 0;
	int32             PendingColorRowPitch = 0;
	FCriticalSection  ColorRawMutex;
	std::atomic<bool> bColorRawPending{false};
	FColorFrameCameras ColorCameras;

	TArray<uint8>     PendingDepthRaw;
	int32             PendingDepthW        = 0;
	int32             PendingDepthH        = 0;
	int32             PendingDepthRowPitch = 0;
	FCriticalSection  DepthRawMutex;
	std::atomic<bool> bDepthRawPending{false};

	TArray<uint8>     PendingNormalRaw;
	int32             PendingNormalW        = 0;
	int32             PendingNormalH        = 0;
	int32             PendingNormalRowPitch = 0;
	FCriticalSection  NormalRawMutex;
	std::atomic<bool> bNormalRawPending{false};

	TArray<uint8>     PendingMatteRaw;
	int32             PendingMatteW        = 0;
	int32             PendingMatteH        = 0;
	int32             PendingMatteRowPitch = 0;
	FCriticalSection  MatteRawMutex;
	std::atomic<bool> bMatteRawPending{false};

	TArray<uint8>     PendingAnnotationRaw;
	int32             PendingAnnotationW        = 0;
	int32             PendingAnnotationH        = 0;
	int32             PendingAnnotationRowPitch = 0;
	FCriticalSection  AnnotationRawMutex;
	std::atomic<bool> bAnnotationRawPending{false};

	TArray<uint8> ColorConsumeScratch;
	TArray<uint8> DepthConsumeScratch;
	TArray<uint8> NormalConsumeScratch;
	TArray<uint8> MatteConsumeScratch;
	TArray<uint8> AnnotationConsumeScratch;

	std::atomic<float> NearDepthCm{0.0f};
	std::atomic<float> FarDepthCm{0.0f};

	std::atomic<uint8> DepthEncoding{1};

	std::atomic<uint8> CaptureStage{static_cast<uint8>(EUnrealCanvasCaptureStage::PostFinal)};

	EUnrealCanvasCaptureStage CaptureStage_RenderFrame  = EUnrealCanvasCaptureStage::PostFinal;
	EUnrealCanvasCaptureStage EffectiveCaptureStage_RenderFrame = EUnrealCanvasCaptureStage::PostFinal;
	bool                bCaptureStencil_RenderFrame = false;
	bool                bCaptureColor_RenderFrame   = false;
	bool                bShowAnnotationsInViewport_RenderFrame = false;
	class FRDGTexture*  SceneDepthForAnnotations_RenderFrame = nullptr;
	FIntRect            SceneDepthRectForAnnotations_RenderFrame = FIntRect(0, 0, 0, 0);
	bool                bAnnotationEmittedLastFrame_RenderFrame = false;

	bool bTonemapEnabled_RenderFrame = false;
	bool bFXAAEnabled_RenderFrame    = false;
	bool bSMAAEnabled_RenderFrame    = false;

	bool bPostTonemapWasAvailable_LastFrame = false;
	bool bPostFinalWasAvailable_LastFrame   = false;

	static constexpr int32 MaxSuppressedDowngradeFrames = 8;

	int32 StageDowngradeStreak_RenderFrame   = 0;

	bool  bSuppressColorThisFrame_RenderFrame = false;

	bool bColorEnqueuedThisFrame_RenderFrame   = false;
	bool bColorSunkThisFrame_RenderFrame       = false;
	bool bStencilDispatchedThisFrame_RenderFrame = false;

	FCriticalSection ColorSinkMutex;
	TSharedPtr<FColorSink, ESPMode::ThreadSafe> ColorSink;
};
