// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
// The WebGPU RHI module.

#pragma once

#include "CoreMinimal.h"
#include "DynamicRHI.h"
#include "Modules/ModuleInterface.h"

/** Uncaptured WebGPU device errors so far (the harness and the tests read it; 0 is the pass condition) */
extern WEBGPURHI_API std::atomic<int32> GWebGPUErrorCount;

class FWebGPUDynamicRHIModule : public IDynamicRHIModule
{
public:
	virtual bool SupportsDynamicReloading() override { return false; }
	virtual bool IsSupported() override;
	virtual bool IsSupported(ERHIFeatureLevel::Type RequestedFeatureLevel) override;
	virtual FDynamicRHI* CreateRHI(ERHIFeatureLevel::Type RequestedFeatureLevel = ERHIFeatureLevel::Num) override;
};

namespace UE::WebGPU
{
	/** Returns the native WGPUDevice handle (void* to avoid exposing webgpu.h in public headers). */
	WEBGPURHI_API void* GetNativeDeviceHandle();
	/** Returns the native WGPUQueue handle. */
	WEBGPURHI_API void* GetNativeQueueHandle();
	/** Returns the native WGPUTexture handle for an RHI texture (must be read on the WebGPU executor thread). */
	WEBGPURHI_API void* GetNativeTextureHandle(FRHITexture* Texture);
	/** Returns the native WGPUBuffer handle for an RHI buffer (must be read on the WebGPU executor thread). */
	WEBGPURHI_API void* GetNativeBufferHandle(FRHIBuffer* Buffer);
	/** Returns the native WGPUTexture handle & dimensions of a Wasm viewport's offscreen back buffer (executor thread). */
	WEBGPURHI_API void* GetViewportOffscreenTextureHandle(FRHIViewport* Viewport, uint32& OutWidth, uint32& OutHeight);
	/** Flushes pending RHI GPU work and runs Work asynchronously on the WebGPU executor thread (browser main thread on Wasm). */
	WEBGPURHI_API void FlushAndRunOnExecutor(TFunction<void()>&& Work);
	/** Runs Work synchronously on the WebGPU executor thread and waits for completion (do not call from executor thread). */
	WEBGPURHI_API void RunOnExecutorAndWait(TFunction<void()>&& Work);
	/** Registers a custom HTML canvas CSS selector (e.g. "#ue-win-1") for a secondary popup window handle. */
	WEBGPURHI_API void RegisterWindowCanvasSelector(void* WindowHandle, const FString& Selector);
	/** Unregisters a secondary popup window handle canvas selector. */
	WEBGPURHI_API void UnregisterWindowCanvasSelector(void* WindowHandle);
	/** Sets whether the WebGPU viewport skips browser requestAnimationFrame pacing (e.g. during offline WebCodecs capture). */
	WEBGPURHI_API void SetOfflineCaptureNoRAF(bool bEnable);
	/** Registers a callback invoked on the WebGPU executor thread after each frame is submitted (for offline WebCodecs capture). */
	WEBGPURHI_API void SetPostPresentCallback(TFunction<void(FRHIViewport*, void*, uint32, uint32)>&& Callback);
}
