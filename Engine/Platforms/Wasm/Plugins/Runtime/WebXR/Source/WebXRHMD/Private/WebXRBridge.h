// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"

#if PLATFORM_WASM
#include <emscripten/proxying.h>
#include <emscripten/threading.h>

extern "C"
{
	/**
	 * Initializes the main-thread WebXR service with the 64-byte-aligned FWebXRSharedState Wasm heap address
	 * (passed as double so Memory64 addresses > 4 GiB preserve all 53 integer bits without BigInt/i32 mismatch)
	 * and asynchronously probes navigator.xr.isSessionSupported('immersive-vr') / 'immersive-ar'.
	 * Must be called on the browser main thread.
	 */
	void wasm_webxr_init(double SharedStatePtr);

	/** Ends any active XRSession, removes gesture UI, releases GPU/GL resources, and unbinds the shared state pointer. Must run on browser main thread. */
	void wasm_webxr_shutdown();

	/**
	 * Arms the DOM user-gesture launcher ("Enter VR" / "Enter AR" overlay button + optional Module['wasmWebXR'] hook).
	 * Mode: 0 = immersive-vr, 1 = immersive-ar.
	 * FeatureFlags: bitmask of EWebXRFeatureRequestFlags.
	 * FramebufferScale: XRWebGLLayer framebufferScaleFactor (e.g. 1.0).
	 * Must run on browser main thread.
	 */
	void wasm_webxr_arm_button(int Mode, int FeatureFlags, double FramebufferScale);

	/** Hides and disarms the DOM user-gesture button. Must run on browser main thread. */
	void wasm_webxr_disarm_button();

	/**
	 * Requests an immersive WebXR session immediately if transient user activation is active on the main thread;
	 * otherwise arms the DOM user-gesture button so the next trusted user click launches the session.
	 * Returns 1 if launched or armed, 0 if navigator.xr is unavailable.
	 * Must run on browser main thread.
	 */
	int wasm_webxr_request_session(int Mode, int FeatureFlags, double FramebufferScale);

	/** Ends the currently active XRSession (if any) and restores 2D canvas presentation. Must run on browser main thread. */
	void wasm_webxr_end_session();

	/**
	 * Triggers a haptic pulse on the controller for Hand (0 = Left, 1 = Right).
	 * Intensity in [0.0, 1.0], DurationMs in milliseconds.
	 * Must run on browser main thread.
	 */
	void wasm_webxr_haptic_pulse(int Hand, double Intensity, double DurationMs);

	/**
	 * Submits the rendered stereo 2*EyeW x EyeH WGPUTexture to WebXR on the browser main thread (WebGPU executor thread).
	 *
	 * Path 1 (Default Universal, UseNativeGpuBinding == 0 or XRGPUBinding unavailable):
	 *   Copies/blits TexturePtr into a main-thread WebGPU OffscreenCanvas, calls transferToImageBitmap() (zero CPU readback),
	 *   and hands the GPU-resident ImageBitmap directly to the main-thread XRWebGLLayer.
	 *
	 * Path 2 (Opt-in Native XRGPUBinding, UseNativeGpuBinding != 0 when XRGPUBinding exists):
	 *   Binds XRGPUBinding + createProjectionLayer and copies left/right eye views directly into getViewSubImage().colorTexture.
	 */
	int wasm_webxr_submit_frame(double SharedStatePtr, double DevicePtr, double TexturePtr, int Width, int Height, int UseNativeGpuBinding);
}

namespace UE::WebXR::Bridge
{
	inline void InitOnMainThread(double SharedStatePtr)
	{
		if (emscripten_is_main_runtime_thread())
		{
			wasm_webxr_init(SharedStatePtr);
			return;
		}
		emscripten_proxy_sync(
			emscripten_proxy_get_system_queue(),
			emscripten_main_runtime_thread_id(),
			[](void* Arg)
			{
				wasm_webxr_init(*static_cast<double*>(Arg));
			},
			&SharedStatePtr);
	}

	inline void ShutdownOnMainThread()
	{
		if (emscripten_is_main_runtime_thread())
		{
			wasm_webxr_shutdown();
			return;
		}
		emscripten_proxy_sync(
			emscripten_proxy_get_system_queue(),
			emscripten_main_runtime_thread_id(),
			[](void*)
			{
				wasm_webxr_shutdown();
			},
			nullptr);
	}

	inline void ArmButtonAsync(int Mode, int FeatureFlags, double FramebufferScale)
	{
		if (emscripten_is_main_runtime_thread())
		{
			wasm_webxr_arm_button(Mode, FeatureFlags, FramebufferScale);
			return;
		}
		struct FArgs { int Mode; int FeatureFlags; double Scale; };
		FArgs* Args = new FArgs{ Mode, FeatureFlags, FramebufferScale };
		if (!emscripten_proxy_async(
			emscripten_proxy_get_system_queue(),
			emscripten_main_runtime_thread_id(),
			[](void* Raw)
			{
				FArgs* Local = static_cast<FArgs*>(Raw);
				wasm_webxr_arm_button(Local->Mode, Local->FeatureFlags, Local->Scale);
				delete Local;
			},
			Args))
		{
			delete Args;
		}
	}

	inline void DisarmButtonAsync()
	{
		if (emscripten_is_main_runtime_thread())
		{
			wasm_webxr_disarm_button();
			return;
		}
		emscripten_proxy_async(
			emscripten_proxy_get_system_queue(),
			emscripten_main_runtime_thread_id(),
			[](void*)
			{
				wasm_webxr_disarm_button();
			},
			nullptr);
	}

	inline int RequestSessionOnMainThread(int Mode, int FeatureFlags, double FramebufferScale)
	{
		if (emscripten_is_main_runtime_thread())
		{
			return wasm_webxr_request_session(Mode, FeatureFlags, FramebufferScale);
		}
		struct FReqArgs { int Mode; int FeatureFlags; double Scale; int Result; };
		FReqArgs Args{ Mode, FeatureFlags, FramebufferScale, 0 };
		emscripten_proxy_sync(
			emscripten_proxy_get_system_queue(),
			emscripten_main_runtime_thread_id(),
			[](void* Raw)
			{
				FReqArgs* Local = static_cast<FReqArgs*>(Raw);
				Local->Result = wasm_webxr_request_session(Local->Mode, Local->FeatureFlags, Local->Scale);
			},
			&Args);
		return Args.Result;
	}

	inline void EndSessionAsync()
	{
		if (emscripten_is_main_runtime_thread())
		{
			wasm_webxr_end_session();
			return;
		}
		emscripten_proxy_async(
			emscripten_proxy_get_system_queue(),
			emscripten_main_runtime_thread_id(),
			[](void*)
			{
				wasm_webxr_end_session();
			},
			nullptr);
	}

	inline void HapticPulseAsync(int Hand, double Intensity, double DurationMs)
	{
		if (emscripten_is_main_runtime_thread())
		{
			wasm_webxr_haptic_pulse(Hand, Intensity, DurationMs);
			return;
		}
		struct FHapticArgs { int Hand; double Intensity; double DurationMs; };
		FHapticArgs* Args = new FHapticArgs{ Hand, Intensity, DurationMs };
		if (!emscripten_proxy_async(
			emscripten_proxy_get_system_queue(),
			emscripten_main_runtime_thread_id(),
			[](void* Raw)
			{
				FHapticArgs* Local = static_cast<FHapticArgs*>(Raw);
				wasm_webxr_haptic_pulse(Local->Hand, Local->Intensity, Local->DurationMs);
				delete Local;
			},
			Args))
		{
			delete Args;
		}
	}
}
#endif // PLATFORM_WASM
