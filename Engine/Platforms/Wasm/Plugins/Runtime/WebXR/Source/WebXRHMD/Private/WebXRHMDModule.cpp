// Copyright Epic Games, Inc. All Rights Reserved.

#include "IWebXRHMDModule.h"
#include "WebXRHMD.h"
#include "WebXRBridge.h"
#include "WebXRMotionController.h"
#include "WebXRRenderBridge.h"
#include "WebXRSharedState.h"

#include "Features/IModularFeatures.h"
#include "HAL/UnrealMemory.h"
#include "IInputDeviceModule.h"
#include "SceneViewExtension.h"

#if PLATFORM_WASM
#include "WebGPURHI.h"
#endif

namespace
{
	/**
	 * Exposes FWebXRMotionController through UE's IInputDeviceModule modular feature so any platform
	 * application that enumerates InputDevice plugins binds directly to the same WebXR controller & haptic device.
	 */
	class FWebXRInputDeviceModule final : public IInputDeviceModule
	{
	public:
		void Register(TWeakPtr<FWebXRHMD, ESPMode::ThreadSafe> InHMD)
		{
			WeakHMD = MoveTemp(InHMD);
			if (!bRegistered)
			{
				IModularFeatures::Get().RegisterModularFeature(IInputDeviceModule::GetModularFeatureName(), this);
				bRegistered = true;
			}
		}

		void Unregister()
		{
			if (bRegistered)
			{
				IModularFeatures::Get().UnregisterModularFeature(IInputDeviceModule::GetModularFeatureName(), this);
				bRegistered = false;
			}
			WeakHMD.Reset();
		}

		virtual TSharedPtr<IInputDevice> CreateInputDevice(const TSharedRef<FGenericApplicationMessageHandler>& InMessageHandler) override
		{
			TSharedPtr<FWebXRHMD, ESPMode::ThreadSafe> PinnedHMD = WeakHMD.Pin();
			if (!PinnedHMD.IsValid())
			{
				return nullptr;
			}
			TSharedPtr<FWebXRMotionController, ESPMode::ThreadSafe> Controller = PinnedHMD->GetMotionController();
			if (Controller.IsValid())
			{
				Controller->SetMessageHandler(InMessageHandler);
				Controller->MarkDrivenByInputDeviceModule();
			}
			return Controller;
		}

	private:
		TWeakPtr<FWebXRHMD, ESPMode::ThreadSafe> WeakHMD;
		bool bRegistered = false;
	};
}

class FWebXRHMDModule final : public IWebXRHMDModule
{
public:
	virtual void StartupModule() override
	{
		SharedState = static_cast<FWebXRSharedState*>(FMemory::Malloc(sizeof(FWebXRSharedState), alignof(FWebXRSharedState)));
		if (SharedState)
		{
			new (SharedState) FWebXRSharedState();
			SharedState->InitializeDefaults();
#if PLATFORM_WASM
			UE::WebXR::Bridge::InitOnMainThread(static_cast<double>(reinterpret_cast<uintptr_t>(SharedState)));
#endif
		}

		IWebXRHMDModule::StartupModule();
	}

	virtual void ShutdownModule() override
	{
		InputDeviceFeature.Unregister();
		TrackingSystem.Reset();

		IModularFeatures::Get().UnregisterModularFeature(IHeadMountedDisplayModule::GetModularFeatureName(), this);

#if PLATFORM_WASM
		UE::WebXR::Bridge::ShutdownOnMainThread();
		// Drain any in-flight WebGPU executor submission closure referencing SharedState before freeing it.
		if (!emscripten_is_main_runtime_thread() && UE::WebGPU::GetNativeDeviceHandle() != nullptr)
		{
			UE::WebGPU::RunOnExecutorAndWait([]() {});
		}
#endif

		if (SharedState)
		{
			SharedState->~FWebXRSharedState();
			FMemory::Free(SharedState);
			SharedState = nullptr;
		}
	}

	virtual FString GetModuleKeyName() const override
	{
		return FString(TEXT("WebXRHMD"));
	}

	virtual void GetModuleAliases(TArray<FString>& AliasesOut) const override
	{
		AliasesOut.Add(TEXT("WebXR"));
	}

	virtual bool PreInit() override
	{
		return SharedState != nullptr;
	}

	virtual bool IsHMDConnected() override
	{
		if (!SharedState)
		{
			return false;
		}
		const uint32 Caps = SharedState->CapabilityFlags.load(std::memory_order_acquire);
		const bool bProbesDone = (Caps & EWebXRCapabilityFlags::VRProbeComplete) != 0u &&
								 (Caps & EWebXRCapabilityFlags::ARProbeComplete) != 0u;
		if (!bProbesDone)
		{
			return (Caps & EWebXRCapabilityFlags::NavigatorXRPresent) != 0u;
		}
		return (Caps & (EWebXRCapabilityFlags::VRSupported | EWebXRCapabilityFlags::ARSupported)) != 0u;
	}

	virtual FString GetDeviceSystemName() override
	{
		return FString(TEXT("WebXR"));
	}

	virtual bool IsStandaloneStereoOnlyDevice() override
	{
		return false;
	}

	virtual TSharedPtr<IXRTrackingSystem, ESPMode::ThreadSafe> CreateTrackingSystem() override
	{
		if (!SharedState)
		{
			return nullptr;
		}
		if (!TrackingSystem.IsValid())
		{
			TRefCountPtr<FWebXRRenderBridge> RenderBridge = new FWebXRRenderBridge(SharedState);
			TSharedRef<FWebXRHMD, ESPMode::ThreadSafe> NewHMD = FSceneViewExtensions::NewExtension<FWebXRHMD>(SharedState, MoveTemp(RenderBridge));
			if (NewHMD->IsInitialized())
			{
				TrackingSystem = NewHMD;
				InputDeviceFeature.Register(NewHMD);
				UE_LOG(LogWebXRHMD, Log, TEXT("Initialized WebXRHMD tracking system for Wasm WebGPU."));
			}
		}
		return TrackingSystem;
	}

private:
	FWebXRSharedState* SharedState = nullptr;
	TSharedPtr<FWebXRHMD, ESPMode::ThreadSafe> TrackingSystem;
	FWebXRInputDeviceModule InputDeviceFeature;
};

IMPLEMENT_MODULE(FWebXRHMDModule, WebXRHMD)
