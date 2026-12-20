// Copyright Epic Games, Inc. All Rights Reserved.

#include "WebXRRenderBridge.h"
#include "WebXRHMD.h"
#include "WebXRBridge.h"
#include "DynamicRHI.h"
#include "Misc/ScopeExit.h"

#if PLATFORM_WASM
#include "WebGPURHI.h"
#include <emscripten/threading.h>
#endif

FWebXRRenderBridge::FWebXRRenderBridge(FWebXRSharedState* InSharedState)
	: SharedState(InSharedState)
	, RetiredTextureQueue(MakeShared<FRetiredTextureQueue, ESPMode::ThreadSafe>())
{
}

FWebXRRenderBridge::~FWebXRRenderBridge()
{
	RetiredTextureQueue->DrainOnRenderThread();
}

void FWebXRRenderBridge::SetHMD(FWebXRHMD* InHMD)
{
	HMD.store(InHMD, std::memory_order_release);
}

void FWebXRRenderBridge::SetActiveColorTexture_RenderThread(FRHITexture* InTexture)
{
	ActiveColorTexture_RT = InTexture;
}

void FWebXRRenderBridge::OnBackBufferResize()
{
	RetiredTextureQueue->DrainOnRenderThread();
}

bool FWebXRRenderBridge::NeedsNativePresent()
{
	if (!SharedState || SharedState->SessionActive.load(std::memory_order_acquire) == 0u)
	{
		return true;
	}
	return bSpectatorMirrorEnabled.load(std::memory_order_relaxed);
}

bool FWebXRRenderBridge::SubmitActiveStereoFrame()
{
	if (!SharedState || SharedState->SessionActive.load(std::memory_order_acquire) == 0u)
	{
		return false;
	}

#if PLATFORM_WASM
	FRHITexture* ColorTexture = ActiveColorTexture_RT.GetReference();
	if (!ColorTexture || UE::WebGPU::GetNativeDeviceHandle() == nullptr)
	{
		return false;
	}

	const FIntVector SizeXYZ = ColorTexture->GetSizeXYZ();
	if (SizeXYZ.X <= 0 || SizeXYZ.Y <= 0)
	{
		return false;
	}

	FTextureRHIRef TexRef = ActiveColorTexture_RT;
	TSharedRef<FRetiredTextureQueue, ESPMode::ThreadSafe> LocalRetiredQueue = RetiredTextureQueue;
	FWebXRSharedState* LocalSharedState = SharedState;
	const int32 Width = SizeXYZ.X;
	const int32 Height = SizeXYZ.Y;
	const int32 UseNativeBindingFlag = bUseNativeGPUBinding.load(std::memory_order_relaxed) ? 1 : 0;

	UE::WebGPU::FlushAndRunOnExecutor(
		[LocalSharedState, TexRef = MoveTemp(TexRef), LocalRetiredQueue = MoveTemp(LocalRetiredQueue), Width, Height, UseNativeBindingFlag]() mutable
		{
			ON_SCOPE_EXIT
			{
				LocalRetiredQueue->RetireFromExecutor(MoveTemp(TexRef));
			};

			if (!LocalSharedState || LocalSharedState->SessionActive.load(std::memory_order_acquire) == 0u)
			{
				return;
			}

			void* NativeDevice = UE::WebGPU::GetNativeDeviceHandle();
			void* NativeTexture = UE::WebGPU::GetNativeTextureHandle(TexRef.GetReference());
			if (!NativeDevice || !NativeTexture)
			{
				return;
			}

			const double SharedAddr = static_cast<double>(reinterpret_cast<uintptr_t>(LocalSharedState));
			const double DeviceAddr = static_cast<double>(reinterpret_cast<uintptr_t>(NativeDevice));
			const double TextureAddr = static_cast<double>(reinterpret_cast<uintptr_t>(NativeTexture));

			wasm_webxr_submit_frame(
				SharedAddr,
				DeviceAddr,
				TextureAddr,
				Width,
				Height,
				UseNativeBindingFlag);
		});

	return true;
#else
	return false;
#endif
}

bool FWebXRRenderBridge::Present(FRHIViewport* Viewport, IRHICommandContext& RHICmdContext, int32& InOutSyncInterval)
{
	RetiredTextureQueue->DrainOnRenderThread();

	if (!SharedState || SharedState->SessionActive.load(std::memory_order_acquire) == 0u)
	{
#if PLATFORM_WASM
		bSubmittedFrameThisPresent = false;
#endif
		// XRSession is not active: fall back to standard 2D canvas presentation and rAF pacing.
		return true;
	}

#if PLATFORM_WASM
	PreSubmitFrameSerial = SharedState->FrameSerial.load(std::memory_order_acquire);
	bSubmittedFrameThisPresent = SubmitActiveStereoFrame();
#else
	SubmitActiveStereoFrame();
#endif

	if (FWebXRHMD* HMDInstance = HMD.load(std::memory_order_acquire))
	{
		HMDInstance->OnFinishRendering_RHIThread();
	}

	// Signal WebGPU viewport present that WebXR handles stereo presentation.
	InOutSyncInterval = 0;
	return bSpectatorMirrorEnabled.load(std::memory_order_relaxed);
}

bool FWebXRRenderBridge::PresentOnSubmissionThread(int32& InOutSyncInterval)
{
	RetiredTextureQueue->DrainOnRenderThread();

	if (!SharedState || SharedState->SessionActive.load(std::memory_order_acquire) == 0u)
	{
#if PLATFORM_WASM
		bSubmittedFrameThisPresent = false;
#endif
		return true;
	}

#if PLATFORM_WASM
	PreSubmitFrameSerial = SharedState->FrameSerial.load(std::memory_order_acquire);
	bSubmittedFrameThisPresent = SubmitActiveStereoFrame();
#else
	SubmitActiveStereoFrame();
#endif

	InOutSyncInterval = 0;
	return bSpectatorMirrorEnabled.load(std::memory_order_relaxed);
}

void FWebXRRenderBridge::PostPresent()
{
#if PLATFORM_WASM
	if (!bSubmittedFrameThisPresent || !SharedState)
	{
		return;
	}
	bSubmittedFrameThisPresent = false;

	if (emscripten_is_main_runtime_thread())
	{
		return;
	}

	if (SharedState->SessionActive.load(std::memory_order_acquire) == 0u)
	{
		return;
	}

	const uint32 CurrentSerial = SharedState->FrameSerial.load(std::memory_order_acquire);
	if (CurrentSerial != PreSubmitFrameSerial)
	{
		return;
	}

	// Bounded wait on the render worker thread for the next xrSession.requestAnimationFrame tick
	// (woken immediately by Atomics.notify in library_wasm_webxr.js): 90 ms while hidden, 200 ms while visible.
	const uint32 SessionState = SharedState->SessionState.load(std::memory_order_acquire);
	const double TimeoutMs = (SessionState == static_cast<uint32>(EWebXRSessionState::Hidden)) ? 90.0 : 200.0;
	emscripten_futex_wait(reinterpret_cast<volatile void*>(&SharedState->FrameSerial), PreSubmitFrameSerial, TimeoutMs);
#endif
}
