// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
// WasmForge Editor Companion WebGPU Preview & Live Viewport Camera Sync.

#pragma once

#include "CoreMinimal.h"
#include "Containers/Ticker.h"
#include "HAL/PlatformProcess.h"
#include "Interfaces/IHttpRequest.h"

namespace UE::WasmPlatformEditor
{
	/**
	 * Manages a side-by-side borderless Chrome/Edge companion WebGPU preview window backed by
	 * wasmforge-cli serve (or serve.py fallback), plus optional 20 Hz live Editor viewport camera sync
	 * relayed over POST /__wasmforge/editor-camera -> SSE -> wasmforge-bridge.js -> UWasmWebBridgeSubsystem.
	 */
	class FWasmForgeCompanionPreview
	{
	public:
		void RegisterMenus();
		void Shutdown();

		/** Launch or focus a companion WebGPU preview window for Tier ("desktop", "deferred", "forward", "compat"). */
		bool Launch(const FString& Tier = TEXT("desktop"), const FString& StageOverride = FString(), int32 PreferredPort = 8910, bool bEnableCameraSync = true, bool bOpenBrowser = true);

		/** Stop the local preview server process and release browser camera sync. */
		void Stop();

		/** Toggle or explicitly set live Editor viewport camera sync. */
		void SetCameraSyncEnabled(bool bEnabled);
		bool IsCameraSyncEnabled() const { return bCameraSyncEnabled; }
		bool IsServerRunning() const;

		/** Console command entrypoints: Wasm.Preview / Wasm.PreviewStop / Wasm.CameraSync */
		void ExecPreview(const TArray<FString>& Args);
		void ExecPreviewStop(const TArray<FString>& Args);
		void ExecCameraSync(const TArray<FString>& Args);

	private:
		bool EnsureServerStarted(const FString& StageDir, int32 PreferredPort);
		FString ResolveStageDirectory(const FString& StageOverride) const;
		bool FindServerExecutable(FString& OutExe, FString& OutArgsPrefix) const;
		FString FindCompanionBrowserExecutable() const;
		void OpenCompanionBrowser(const FString& Url) const;
		void NotifyUser(const FText& Message, bool bIsError = false) const;

		bool TickCameraSync(float DeltaTime);
		void PostCameraPayload(const FString& JsonBody);
		void StopServerProcessOnly();
		void ExtendMenus();

		FProcHandle ServerProc;
		void* ServerReadPipe = nullptr;
		void* ServerWritePipe = nullptr;
		FString ActiveStageDir;
		int32 ActivePort = 8910;

		bool bCameraSyncEnabled = false;
		bool bHasLastCamera = false;
		bool bPostInFlight = false;
		FVector LastCamLocation = FVector::ZeroVector;
		FRotator LastCamRotation = FRotator::ZeroRotator;
		float LastCamFov = 90.0f;

		FTSTicker::FDelegateHandle CameraTicker;
		TSharedPtr<IHttpRequest, ESPMode::ThreadSafe> ActiveHttpRequest;
	};
}
