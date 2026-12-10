// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "SceneCaptureService.h"
#include "UnrealCanvasGBufferCapture.h"
#include "SceneViewExtension.h"
#include "HAL/IConsoleManager.h"

static TAutoConsoleVariable<int32> CVarAnnotationFill(
	TEXT("r.UnrealCanvas.Annotation.Fill"), 1,
	TEXT("3D annotation proxy rasterizer: draw solid filled faces (1) or edges/outline only (0). Default 1."),
	ECVF_Default);

static TAutoConsoleVariable<float> CVarAnnotationEdgeThickness(
	TEXT("r.UnrealCanvas.Annotation.EdgeThickness"), 0.0f,
	TEXT("3D annotation proxy edge (outline) thickness in the rasterizer. 0 = no edges (default)."),
	ECVF_Default);

FSceneCaptureService& FSceneCaptureService::Get()
{
	static FSceneCaptureService Instance;
	return Instance;
}

TSharedPtr<FUnrealCanvasGBufferCapture, ESPMode::ThreadSafe> FSceneCaptureService::PinCapture() const
{
	FScopeLock Lock(&StateMutex);
	return Capture;
}

void FSceneCaptureService::AddCaptureRef(ECaptureClient Client)
{
	{
		FScopeLock Lock(&StateMutex);
		++ClientRefs[(int32)Client];
		++TotalRefs;
	}
	// No ApplyEffectiveGates: nothing here touches ClientGates; EnsureCaptureCreated pushes on create.
	EnsureCaptureCreated();
}

void FSceneCaptureService::ReleaseCaptureRef(ECaptureClient Client)
{
	{
		FScopeLock Lock(&StateMutex);
		if (ClientRefs[(int32)Client] > 0)
		{
			--ClientRefs[(int32)Client];
			--TotalRefs;
		}
		// A released client holds no demands, so teardown is a release and nothing else.
		if (ClientRefs[(int32)Client] == 0)
		{
			for (int32 G = 0; G < (int32)ECaptureGate::Count; ++G)
			{
				ClientGates[(int32)Client][G] = false;
			}
		}
	}
	ApplyEffectiveGates();
	DestroyCaptureIfUnreferenced();
}

void FSceneCaptureService::SetClientGate(ECaptureClient Client, ECaptureGate Gate, bool bEnable)
{
	{
		FScopeLock Lock(&StateMutex);
		if (ClientGates[(int32)Client][(int32)Gate] == bEnable)
		{
			return;
		}
		ClientGates[(int32)Client][(int32)Gate] = bEnable;
	}
	ApplyEffectiveGates();
}

void FSceneCaptureService::ApplyEffectiveGates()
{
	// Game thread only: recompute-then-push is not atomic and a lost update is never re-pushed.
	check(IsInGameThread());
	bool Effective[(int32)ECaptureGate::Count] = {};
	TSharedPtr<FUnrealCanvasGBufferCapture, ESPMode::ThreadSafe> Cap;
	{
		FScopeLock Lock(&StateMutex);
		for (int32 C = 0; C < (int32)ECaptureClient::Count; ++C)
		{
			for (int32 G = 0; G < (int32)ECaptureGate::Count; ++G)
			{
				Effective[G] |= ClientGates[C][G];
			}
		}
		Cap = Capture;
	}

	if (Cap.IsValid())
	{
		Cap->SetCaptureColor     (Effective[(int32)ECaptureGate::Color]);
		Cap->SetCaptureDepth     (Effective[(int32)ECaptureGate::Depth]);
		Cap->SetCaptureNormal    (Effective[(int32)ECaptureGate::Normal]);
		Cap->SetCaptureStencil   (Effective[(int32)ECaptureGate::Stencil]);
		Cap->SetCaptureStencilIds(Effective[(int32)ECaptureGate::StencilIds]);
	}

	ApplyCustomDepthForStencil(Effective[(int32)ECaptureGate::Stencil]);
}

// 3 = depth + the 8-bit stencil buffer; at 1 AssignStencilID's writes are never read.
void FSceneCaptureService::ApplyCustomDepthForStencil(bool bWantStencil)
{
	check(IsInGameThread());
	IConsoleVariable* CVar = IConsoleManager::Get().FindConsoleVariable(TEXT("r.CustomDepth"));
	if (!CVar)
	{
		return;
	}
	if (bWantStencil)
	{
		if (CVar->GetInt() < 3)
		{
			if (SavedCustomDepth == INDEX_NONE)
			{
				SavedCustomDepth = CVar->GetInt();
			}
			CVar->Set(3, ECVF_SetByCode);
		}
	}
	else if (SavedCustomDepth != INDEX_NONE)
	{
		CVar->Set(SavedCustomDepth, ECVF_SetByCode);
		SavedCustomDepth = INDEX_NONE;
	}
}

bool FSceneCaptureService::IsCaptureActive() const
{
	FScopeLock Lock(&StateMutex);
	return TotalRefs > 0 && Capture.IsValid();
}

void FSceneCaptureService::EnsureCaptureCreated()
{
	{
		FScopeLock Lock(&StateMutex);
		if (Capture.IsValid() || TotalRefs <= 0)
		{
			return;
		}
	}
	TSharedRef<FUnrealCanvasGBufferCapture, ESPMode::ThreadSafe> New =
		FSceneViewExtensions::NewExtension<FUnrealCanvasGBufferCapture>();
	{
		FScopeLock Lock(&StateMutex);
		if (Capture.IsValid())
		{
			return;
		}
		Capture = New;
	}
	ApplyAllStateToCapture();
	// Seeds a new SVE with the per-client union; ApplyAllStateToCapture owns the global settings.
	ApplyEffectiveGates();
}

void FSceneCaptureService::DestroyCaptureIfUnreferenced()
{
	FScopeLock Lock(&StateMutex);
	if (TotalRefs <= 0)
	{
		Capture.Reset();
	}
}

void FSceneCaptureService::ApplyAllStateToCapture()
{
	TSharedPtr<FUnrealCanvasGBufferCapture, ESPMode::ThreadSafe> Cap;
	bool  bAnnotations, bShowAnnotations;
	EUnrealCanvasCaptureStage Stage;
	float NearCm, FarCm;
	uint8 Encoding;
	int32 Width, Height;
	FViewport* Viewport;
	TArray<FViewport*> Overlays;
	TArray<FUnrealCanvasStencilColorEntry> AnnotationColorMap, StencilColorMap;
	TSharedPtr<FUnrealCanvasGBufferCapture::FColorSink, ESPMode::ThreadSafe> Sink;
	{
		FScopeLock Lock(&StateMutex);
		Cap = Capture;
		Sink = ColorSink;
		bAnnotations = bCaptureAnnotations;
		bShowAnnotations = bShowAnnotationsInViewport;
		Stage = CaptureStage; NearCm = NearDepthCm; FarCm = FarDepthCm;
		Encoding = DepthEncoding; Width = TargetW; Height = TargetH; Viewport = TargetViewport;
		Overlays = OverlayViewports;
		AnnotationColorMap = CachedAnnotationColorMap; StencilColorMap = CachedStencilColorMap;
	}
	if (!Cap.IsValid())
	{
		return;
	}
	Cap->SetCaptureAnnotations(bAnnotations);
	Cap->SetShowAnnotationsInViewport(bShowAnnotations);
	Cap->SetCaptureStage(Stage);
	Cap->SetDepthRange(NearCm, FarCm);
	Cap->SetDepthEncoding(Encoding);
	Cap->SetTargetDimensions(Width, Height);
	if (Viewport)
	{
		Cap->SetTargetViewport(Viewport);
	}
	Cap->SetOverlayViewports(Overlays);
	Cap->SetStencilColorMap(StencilColorMap);
	Cap->SetAnnotationColorMap(AnnotationColorMap);
	Cap->SetColorSink(MoveTemp(Sink));
	ApplyProxiesToCapture();
	Cap->SetInitialized(true);
}

void FSceneCaptureService::ApplyProxiesToCapture()
{
	TSharedPtr<FUnrealCanvasGBufferCapture, ESPMode::ThreadSafe> Cap;
	TArray<FUnrealCanvasProxyInstance> Proxies;
	{
		FScopeLock Lock(&StateMutex);
		Cap = Capture;
		Proxies = CachedProxies;
	}
	if (!Cap.IsValid())
	{
		return;
	}
	const bool  bFill = CVarAnnotationFill.GetValueOnAnyThread() != 0;
	const float EdgeThickness = FMath::Max(0.0f, CVarAnnotationEdgeThickness.GetValueOnAnyThread());
	for (FUnrealCanvasProxyInstance& Proxy : Proxies)
	{
		Proxy.Params.Z = bFill ? 1.0f : 0.0f;
		Proxy.Params.W = EdgeThickness;
	}
	Cap->SetProxyInstances(Proxies);
	Cap->SetCaptureProxies(Proxies.Num() > 0);
}

#define UNREALCANVAS_SERVICE_FORWARD_BOOL(Field, SveSetter)                     \
	{                                                                    \
		TSharedPtr<FUnrealCanvasGBufferCapture, ESPMode::ThreadSafe> Cap;      \
		{ FScopeLock Lock(&StateMutex); Field = bEnable; Cap = Capture; }\
		if (Cap.IsValid()) { Cap->SveSetter(bEnable); }                  \
	}

void FSceneCaptureService::SetCaptureAnnotations(bool bEnable) UNREALCANVAS_SERVICE_FORWARD_BOOL(bCaptureAnnotations, SetCaptureAnnotations)

#undef UNREALCANVAS_SERVICE_FORWARD_BOOL

void FSceneCaptureService::RequestFreshCapture()
{
	TSharedPtr<FUnrealCanvasGBufferCapture, ESPMode::ThreadSafe> Cap;
	{ FScopeLock Lock(&StateMutex); Cap = Capture; }
	if (Cap.IsValid()) { Cap->RequestFreshCapture(); }
}

void FSceneCaptureService::SetCaptureProxies(bool bEnable)
{
	TSharedPtr<FUnrealCanvasGBufferCapture, ESPMode::ThreadSafe> Cap;
	{ FScopeLock Lock(&StateMutex); bCaptureProxies = bEnable; Cap = Capture; }
	if (Cap.IsValid()) { Cap->SetCaptureProxies(bEnable); }
}

void FSceneCaptureService::SetProxyInstances(const TArray<FUnrealCanvasProxyInstance>& InProxyInstances)
{
	{ FScopeLock Lock(&StateMutex); CachedProxies = InProxyInstances; }
	ApplyProxiesToCapture();
}

void FSceneCaptureService::SetAnnotationColorMap(const TArray<FUnrealCanvasStencilColorEntry>& InColorMap)
{
	TSharedPtr<FUnrealCanvasGBufferCapture, ESPMode::ThreadSafe> Cap;
	{ FScopeLock Lock(&StateMutex); CachedAnnotationColorMap = InColorMap; Cap = Capture; }
	if (Cap.IsValid()) { Cap->SetAnnotationColorMap(InColorMap); }
}

void FSceneCaptureService::SetStencilColorMap(const TArray<FUnrealCanvasStencilColorEntry>& InColorMap)
{
	TSharedPtr<FUnrealCanvasGBufferCapture, ESPMode::ThreadSafe> Cap;
	{ FScopeLock Lock(&StateMutex); CachedStencilColorMap = InColorMap; Cap = Capture; }
	if (Cap.IsValid()) { Cap->SetStencilColorMap(InColorMap); }
}

void FSceneCaptureService::SetAnnotationJson(const TArray<uint8>& InJson)
{
	FScopeLock Lock(&StateMutex);
	CachedAnnotationJson = InJson;
}

void FSceneCaptureService::SetShowAnnotationsInViewport(bool bEnable)
{
	TSharedPtr<FUnrealCanvasGBufferCapture, ESPMode::ThreadSafe> Cap;
	{ FScopeLock Lock(&StateMutex); bShowAnnotationsInViewport = bEnable; Cap = Capture; }
	if (Cap.IsValid()) { Cap->SetShowAnnotationsInViewport(bEnable); }
}

bool FSceneCaptureService::IsShowAnnotationsInViewport() const
{
	FScopeLock Lock(&StateMutex);
	return bShowAnnotationsInViewport;
}

void FSceneCaptureService::SetCaptureStage(EUnrealCanvasCaptureStage Stage)
{
	TSharedPtr<FUnrealCanvasGBufferCapture, ESPMode::ThreadSafe> Cap;
	{ FScopeLock Lock(&StateMutex); CaptureStage = Stage; Cap = Capture; }
	if (Cap.IsValid()) { Cap->SetCaptureStage(Stage); }
}

void FSceneCaptureService::SetDepthRange(float NearCm, float FarCm)
{
	TSharedPtr<FUnrealCanvasGBufferCapture, ESPMode::ThreadSafe> Cap;
	{ FScopeLock Lock(&StateMutex); NearDepthCm = NearCm; FarDepthCm = FarCm; Cap = Capture; }
	if (Cap.IsValid()) { Cap->SetDepthRange(NearCm, FarCm); }
}

void FSceneCaptureService::SetDepthEncoding(uint8 Encoding)
{
	TSharedPtr<FUnrealCanvasGBufferCapture, ESPMode::ThreadSafe> Cap;
	{ FScopeLock Lock(&StateMutex); DepthEncoding = Encoding; Cap = Capture; }
	if (Cap.IsValid()) { Cap->SetDepthEncoding(Encoding); }
}

void FSceneCaptureService::SetTargetViewport(FViewport* Viewport)
{
	TSharedPtr<FUnrealCanvasGBufferCapture, ESPMode::ThreadSafe> Cap;
	{ FScopeLock Lock(&StateMutex); TargetViewport = Viewport; Cap = Capture; }
	if (Cap.IsValid()) { Cap->SetTargetViewport(Viewport); }
}

void FSceneCaptureService::SetTargetDimensions(int32 Width, int32 Height)
{
	TSharedPtr<FUnrealCanvasGBufferCapture, ESPMode::ThreadSafe> Cap;
	{ FScopeLock Lock(&StateMutex); TargetW = Width; TargetH = Height; Cap = Capture; }
	if (Cap.IsValid()) { Cap->SetTargetDimensions(Width, Height); }
}

void FSceneCaptureService::SetOverlayViewports(const TArray<FViewport*>& Viewports)
{
	TSharedPtr<FUnrealCanvasGBufferCapture, ESPMode::ThreadSafe> Cap;
	{ FScopeLock Lock(&StateMutex); OverlayViewports = Viewports; Cap = Capture; }
	if (Cap.IsValid()) { Cap->SetOverlayViewports(Viewports); }
}

void FSceneCaptureService::SetColorSink(TSharedPtr<FUnrealCanvasGBufferCapture::FColorSink, ESPMode::ThreadSafe> Sink)
{
	TSharedPtr<FUnrealCanvasGBufferCapture, ESPMode::ThreadSafe> Cap;
	{ FScopeLock Lock(&StateMutex); ColorSink = Sink; Cap = Capture; }
	if (Cap.IsValid()) { Cap->SetColorSink(MoveTemp(Sink)); }
}

bool FSceneCaptureService::TryConsumeColor(TArray<uint8>& OutRgba, int32& OutWidth, int32& OutHeight, int32 TargetWidth, int32 TargetHeight)
{
	TSharedPtr<FUnrealCanvasGBufferCapture, ESPMode::ThreadSafe> Cap = PinCapture();
	return Cap.IsValid() && Cap->TryConsumeColor(OutRgba, OutWidth, OutHeight, TargetWidth, TargetHeight);
}

bool FSceneCaptureService::TryGetConsumedColorCamera(FUnrealCanvasViewCamera& OutCamera)
{
	TSharedPtr<FUnrealCanvasGBufferCapture, ESPMode::ThreadSafe> Cap = PinCapture();
	return Cap.IsValid() && Cap->TryGetConsumedColorCamera(OutCamera);
}

bool FSceneCaptureService::TryConsumeDepth(TArray<uint8>& OutRgba, int32& OutWidth, int32& OutHeight)
{
	TSharedPtr<FUnrealCanvasGBufferCapture, ESPMode::ThreadSafe> Cap = PinCapture();
	return Cap.IsValid() && Cap->TryConsumeDepth(OutRgba, OutWidth, OutHeight);
}

bool FSceneCaptureService::TryConsumeNormal(TArray<uint8>& OutRgba, int32& OutWidth, int32& OutHeight)
{
	TSharedPtr<FUnrealCanvasGBufferCapture, ESPMode::ThreadSafe> Cap = PinCapture();
	return Cap.IsValid() && Cap->TryConsumeNormal(OutRgba, OutWidth, OutHeight);
}

bool FSceneCaptureService::TryConsumeMatte(TArray<uint8>& OutRgba, int32& OutWidth, int32& OutHeight)
{
	TSharedPtr<FUnrealCanvasGBufferCapture, ESPMode::ThreadSafe> Cap = PinCapture();
	return Cap.IsValid() && Cap->TryConsumeMatte(OutRgba, OutWidth, OutHeight);
}

bool FSceneCaptureService::TryConsumeAnnotation(TArray<uint8>& OutRgba, int32& OutWidth, int32& OutHeight)
{
	TSharedPtr<FUnrealCanvasGBufferCapture, ESPMode::ThreadSafe> Cap = PinCapture();
	return Cap.IsValid() && Cap->TryConsumeAnnotation(OutRgba, OutWidth, OutHeight);
}

void FSceneCaptureService::GetVisibleStencilIds(TArray<uint8>& Out)
{
	TSharedPtr<FUnrealCanvasGBufferCapture, ESPMode::ThreadSafe> Cap = PinCapture();
	if (Cap.IsValid()) { Cap->GetVisibleStencilIds(Out); }
	else { Out.Reset(); }
}

void FSceneCaptureService::GetAnnotationJson(TArray<uint8>& Out)
{
	FScopeLock Lock(&StateMutex);
	Out = CachedAnnotationJson;
}
