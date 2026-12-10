// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "HAL/CriticalSection.h"
#include "ISceneCaptureFrameSource.h"
#include "UnrealCanvasGBufferCapture.h"
#include <atomic>

class FViewport;

class UNREALCANVASANNOTATIONSCAPTURE_API FSceneCaptureService : public ISceneCaptureFrameSource
{
public:
	static FSceneCaptureService& Get();

	enum class ECaptureClient : uint8
	{
		Transport     = 0,
		EditorOverlay = 1,
		Offline       = 2,
		Count         = 3,
	};

	/** Passes clients contend over. Each declares what IT needs; the service captures the union. */
	enum class ECaptureGate : uint8
	{
		Color = 0,
		Depth,
		Normal,
		Stencil,
		StencilIds,
		Count,
	};

	void AddCaptureRef(ECaptureClient Client);
	void ReleaseCaptureRef(ECaptureClient Client);
	virtual bool IsCaptureActive() const override;

	/** Declare one pass this client needs; the effective gate is the OR across clients. */
	void SetClientGate(ECaptureClient Client, ECaptureGate Gate, bool bEnable);

	/** Drop every carried-over readback so the next served frame is freshly captured. */
	void RequestFreshCapture();

	void SetCaptureAnnotations(bool bEnable);
	void SetCaptureProxies(bool bEnable);

	void SetProxyInstances(const TArray<FUnrealCanvasProxyInstance>& InProxyInstances);
	void SetAnnotationColorMap(const TArray<FUnrealCanvasStencilColorEntry>& InColorMap);
	void SetStencilColorMap(const TArray<FUnrealCanvasStencilColorEntry>& InColorMap);
	void SetAnnotationJson(const TArray<uint8>& InJson);

	void SetShowAnnotationsInViewport(bool bEnable);
	bool IsShowAnnotationsInViewport() const;

	void SetCaptureStage(EUnrealCanvasCaptureStage Stage);
	void SetDepthRange(float NearCm, float FarCm);
	void SetDepthEncoding(uint8 Encoding);
	void SetTargetViewport(FViewport* Viewport);
	void SetTargetDimensions(int32 Width, int32 Height);
	/** Viewports that show the annotation overlay. Capture stays on the target viewport. */
	void SetOverlayViewports(const TArray<FViewport*>& Viewports);
	/** See FUnrealCanvasGBufferCapture::SetColorSink. Kept across a capture that is destroyed and created again. */
	void SetColorSink(TSharedPtr<FUnrealCanvasGBufferCapture::FColorSink, ESPMode::ThreadSafe> Sink);

	virtual bool TryConsumeColor(TArray<uint8>& OutRgba, int32& OutWidth, int32& OutHeight, int32 TargetWidth, int32 TargetHeight) override;
	virtual bool TryGetConsumedColorCamera(FUnrealCanvasViewCamera& OutCamera) override;
	virtual bool TryConsumeDepth(TArray<uint8>& OutRgba, int32& OutWidth, int32& OutHeight) override;
	virtual bool TryConsumeNormal(TArray<uint8>& OutRgba, int32& OutWidth, int32& OutHeight) override;
	virtual bool TryConsumeMatte(TArray<uint8>& OutRgba, int32& OutWidth, int32& OutHeight) override;
	virtual bool TryConsumeAnnotation(TArray<uint8>& OutRgba, int32& OutWidth, int32& OutHeight) override;
	virtual void GetVisibleStencilIds(TArray<uint8>& Out) override;
	virtual void GetAnnotationJson(TArray<uint8>& Out) override;

private:
	FSceneCaptureService() = default;

	void EnsureCaptureCreated();
	void DestroyCaptureIfUnreferenced();
	/** Recompute every gate as the OR across clients and push it. Game thread, StateMutex unheld. */
	void ApplyEffectiveGates();
	/** r.CustomDepth follows the effective stencil gate, at ONE priority (SetByCode loses to SetByConsole). */
	void ApplyCustomDepthForStencil(bool bWantStencil);
	void ApplyAllStateToCapture();
	void ApplyProxiesToCapture();

	TSharedPtr<FUnrealCanvasGBufferCapture, ESPMode::ThreadSafe> PinCapture() const;

	mutable FCriticalSection StateMutex;
	TSharedPtr<FUnrealCanvasGBufferCapture, ESPMode::ThreadSafe> Capture;
	int32 ClientRefs[(int32)ECaptureClient::Count] = { 0, 0, 0 };
	int32 TotalRefs = 0;

	/** Per-client demands; the effective gate is the OR down each column. */
	bool  ClientGates[(int32)ECaptureClient::Count][(int32)ECaptureGate::Count] = {};
	bool  bCaptureAnnotations = true;
	/** Pre-raise r.CustomDepth, restored when no client wants stencil. INDEX_NONE = not owned. */
	int32 SavedCustomDepth = INDEX_NONE;
	bool  bCaptureProxies     = false;
	bool  bShowAnnotationsInViewport = true;
	EUnrealCanvasCaptureStage CaptureStage = EUnrealCanvasCaptureStage::PostFinal;
	float NearDepthCm = 0.0f;
	float FarDepthCm  = 0.0f;
	uint8 DepthEncoding = 1;
	int32 TargetW = 0;
	int32 TargetH = 0;
	FViewport* TargetViewport = nullptr;
	TArray<FViewport*> OverlayViewports;
	TArray<FUnrealCanvasProxyInstance>     CachedProxies;
	TArray<FUnrealCanvasStencilColorEntry> CachedAnnotationColorMap;
	TArray<FUnrealCanvasStencilColorEntry> CachedStencilColorMap;
	TArray<uint8>                    CachedAnnotationJson;
	TSharedPtr<FUnrealCanvasGBufferCapture::FColorSink, ESPMode::ThreadSafe> ColorSink;
};
