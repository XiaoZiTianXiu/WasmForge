// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "HAL/CriticalSection.h"
#include "Misc/ScopeLock.h"
#include "XRRenderBridge.h"
#include "WebXRSharedState.h"

#include <atomic>

class FWebXRHMD;

/**
 * RHI CustomPresent render bridge for Wasm WebXR.
 *
 * Flushes WebGPU RHI work and submits the active 2*EyeW x EyeH stereo swapchain texture on the browser main thread
 * (WebGPU executor thread) to either:
 *   - Path 1 (Default Universal): WebGPU OffscreenCanvas -> GPU-resident ImageBitmap -> main-thread XRWebGLLayer, or
 *   - Path 2 (Opt-in Native XRGPUBinding): direct WebGPU XRGPUBinding projection layer copy,
 * and paces the render thread against xrSession.requestAnimationFrame in PostPresent().
 */
class FWebXRRenderBridge final : public FXRRenderBridge
{
public:
	explicit FWebXRRenderBridge(FWebXRSharedState* InSharedState);
	virtual ~FWebXRRenderBridge() override;

	void SetHMD(FWebXRHMD* InHMD);
	void SetActiveColorTexture_RenderThread(FRHITexture* InTexture);
	void SetUseNativeGPUBinding_RenderThread(bool bInEnable) { bUseNativeGPUBinding.store(bInEnable, std::memory_order_relaxed); }
	void SetSpectatorMirrorEnabled_RenderThread(bool bInEnable) { bSpectatorMirrorEnabled.store(bInEnable, std::memory_order_relaxed); }
	bool IsSpectatorMirrorEnabled() const { return bSpectatorMirrorEnabled.load(std::memory_order_relaxed); }

	// FRHICustomPresent / FXRRenderBridge interface
	virtual void OnBackBufferResize() override;
	virtual bool NeedsNativePresent() override;
	virtual bool Present(FRHIViewport* Viewport, IRHICommandContext& RHICmdContext, int32& InOutSyncInterval) override;
	virtual bool PresentOnSubmissionThread(int32& InOutSyncInterval) override;
	virtual void PostPresent() override;

private:
	struct FRetiredTextureQueue
	{
		FCriticalSection Lock;
		TArray<FTextureRHIRef> Textures;

		void RetireFromExecutor(FTextureRHIRef&& InTexture)
		{
			if (!InTexture.IsValid())
			{
				return;
			}
			FScopeLock Scope(&Lock);
			Textures.Add(MoveTemp(InTexture));
		}

		void DrainOnRenderThread()
		{
			TArray<FTextureRHIRef> Local;
			{
				FScopeLock Scope(&Lock);
				if (Textures.IsEmpty())
				{
					return;
				}
				Local = MoveTemp(Textures);
			}
			// Destroying Local here releases FRHITexture references strictly on the render side.
		}
	};

	bool SubmitActiveStereoFrame();

	FWebXRSharedState* SharedState = nullptr;
	std::atomic<FWebXRHMD*> HMD { nullptr };
	FTextureRHIRef ActiveColorTexture_RT;
	TSharedRef<FRetiredTextureQueue, ESPMode::ThreadSafe> RetiredTextureQueue;
	std::atomic<bool> bUseNativeGPUBinding { false };
	std::atomic<bool> bSpectatorMirrorEnabled { false };

#if PLATFORM_WASM
	uint32 PreSubmitFrameSerial = 0u;
	bool bSubmittedFrameThisPresent = false;
#endif
};
