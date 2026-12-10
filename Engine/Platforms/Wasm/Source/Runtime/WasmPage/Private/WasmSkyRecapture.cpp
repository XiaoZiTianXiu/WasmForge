// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
// UE 5.9 Wasm: recapture sky lights once a loaded map's async loading settles.
// A cooked game captures a captured-scene sky light as soon as its level is visible and never again; only editor builds wait
// for shader and texture compiling and retry an incomplete capture (USkyLightComponent::UpdateSkyCaptureContentsArray). On the
// web the sky's content is often still streaming in over HTTP at that point, so the capture came out black and shadowed areas
// lit by the sky light stayed near black (Lyra's front end and L_Expanse; r.SkylightRecapture fixed them at once).

#include "WasmSkyRecapture.h"
#include "Components/SkyLightComponent.h"
#include "ContentStreaming.h"
#include "ComponentRecreateRenderStateContext.h"
#include "CoreMinimal.h"
#include "Engine/World.h"
#include "HAL/IConsoleManager.h"
#include "Misc/CoreDelegates.h"
#include "Misc/DelayedAutoRegister.h"
#include "SceneView.h"
#include "SceneViewExtension.h"
#include "UObject/UObjectGlobals.h"
#include "UObject/UObjectIterator.h"
#include "UObject/WeakObjectPtr.h"

#if PLATFORM_WASM

namespace UE::WasmPage::SkyRecapture
{
	static int32 GSkyRecaptureAfterLoad = 1;
	static FAutoConsoleVariableRef CVarSkyRecaptureAfterLoad(
		TEXT("Wasm.SkyRecaptureAfterLoad"),
		GSkyRecaptureAfterLoad,
		TEXT("1 (default): after each map load, once no async loading (queued or in flight) has been pending for Wasm.SkyRecaptureIdleFrames frames, ")
		TEXT("mark the map's sky lights dirty so they recapture the fully loaded scene. 0: capture once, as other cooked platforms do"));

	static int32 GSkyRecaptureIdleFrames = 30;
	static FAutoConsoleVariableRef CVarSkyRecaptureIdleFrames(
		TEXT("Wasm.SkyRecaptureIdleFrames"),
		GSkyRecaptureIdleFrames,
		TEXT("Frames with no async loading (queued or in flight) before Wasm.SkyRecaptureAfterLoad recaptures the sky lights (default 30)"));

	static int32 GSkyRecaptureMaxWaitFrames = 1200;
	static FAutoConsoleVariableRef CVarSkyRecaptureMaxWaitFrames(
		TEXT("Wasm.SkyRecaptureMaxWaitFrames"),
		GSkyRecaptureMaxWaitFrames,
		TEXT("Frames after a map load after which Wasm.SkyRecaptureAfterLoad recaptures even if loading or texture streaming has not settled (default 1200)"));

	static int32 GSkyCaptureDynamicShadows = 0;
	static FAutoConsoleVariableRef CVarSkyCaptureDynamicShadows(
		TEXT("Wasm.SkyCaptureDynamicShadows"),
		GSkyCaptureDynamicShadows,
		TEXT("0 (default): sky light and baked reflection captures render without dynamic shadows. 1: with them, as other platforms do. ")
		TEXT("A capture renders its six faces as six scene renderers in one group, and each set up the whole-scene shadows of its ")
		TEXT("128-pixel face: on the mobile tier six 6144x2048 CSM and spot light atlases (288 MB of GPU memory) at every recapture"));

	/** Turns dynamic shadows off in the scene captured into a sky light or a baked reflection capture (runtime captures keep them) */
	class FCaptureShadowsExtension final : public FSceneViewExtensionBase
	{
	public:
		FCaptureShadowsExtension(const FAutoRegister& AutoRegister) : FSceneViewExtensionBase(AutoRegister) {}

		virtual void SetupViewFamily(FSceneViewFamily& ViewFamily) override
		{
			if (GSkyCaptureDynamicShadows == 0 && ViewFamily.Views.Num() > 0 && ViewFamily.Views[0]->bIsReflectionCapture
				&& !ViewFamily.Views[0]->IsRuntimeReflectionCapture())
			{
				ViewFamily.EngineShowFlags.SetDynamicShadows(false);
			}
		}
	};
	static TSharedPtr<FCaptureShadowsExtension, ESPMode::ThreadSafe> GCaptureShadowsExtension;

	/** The world loaded last whose sky lights have not been recaptured yet */
	static TWeakObjectPtr<UWorld> GPendingWorld;
	static int32 GIdleFrames = 0;
	static int32 GWaitedFrames = 0;

	static void OnPostLoadMap(UWorld* World)
	{
		GPendingWorld = World;
		GIdleFrames = 0;
		GWaitedFrames = 0;
	}

	/** Frames left until the render states are recreated after a recapture (0: none pending) */
	static int32 GRecreateInFrames = 0;

	static void OnEndFrame()
	{
		// The recaptured sky light reaches primitives only through new render state: their cached mobile base pass draw commands
		// keep the shader permutation and sky light parameters chosen when they were added (the capture was black or missing then).
		// This is what changing r.SkyLight.RealTimeReflectionCapture at runtime does (FGlobalComponentRecreateRenderStateContext),
		// and the only thing that lit Lyra L_Expanse's mobile tier
		if (GRecreateInFrames > 0 && --GRecreateInFrames == 0)
		{
			FGlobalComponentRecreateRenderStateContext Context;
			UE_LOG(LogTemp, Display, TEXT("Wasm: render states recreated after the sky light recapture"));
		}
		UWorld* World = GPendingWorld.Get();
		if (!World)
		{
			return;
		}
		if (GSkyRecaptureAfterLoad == 0)
		{
			GPendingWorld.Reset();
			return;
		}
		// IsAsyncLoading counts a request from the moment it is queued (GetNumAsyncPackages counts only packages already loading,
		// so a request still waiting in the queue looked idle)
		// Texture streaming too: a capture taken while the materials' textures still stream their first mips samples the black
		// placeholder for each of them (Lyra L_Expanse on the mobile tier)
		const bool bStreaming = IStreamingManager::Get().GetNumWantingResources() > 0;
		GIdleFrames = IsAsyncLoading() || bStreaming ? 0 : GIdleFrames + 1;
		++GWaitedFrames;
		if (GIdleFrames < GSkyRecaptureIdleFrames && GWaitedFrames < GSkyRecaptureMaxWaitFrames)
		{
			return;
		}
		int32 Count = 0;
		for (TObjectIterator<USkyLightComponent> It; It; ++It)
		{
			if (It->GetWorld() == World && It->IsRegistered())
			{
				It->SetCaptureIsDirty();
				++Count;
			}
		}
		UE_LOG(LogTemp, Display, TEXT("Wasm: %s in %s after %d frames: recapturing %d sky light(s)"),
			GIdleFrames >= GSkyRecaptureIdleFrames ? TEXT("loading and texture streaming settled") : TEXT("still loading or streaming at the wait limit"),
			*World->GetMapName(), GWaitedFrames, Count);
		GRecreateInFrames = Count > 0 ? 3 : 0;   // after the capture has rendered (the next frame) and been filtered
		GPendingWorld.Reset();
	}

	bool IsPending()
	{
		return GSkyRecaptureAfterLoad != 0 && (GPendingWorld.IsValid() || GRecreateInFrames > 0);
	}

	static FDelayedAutoRegisterHelper GRegister(EDelayedRegisterRunPhase::ObjectSystemReady, []()
	{
		FCoreUObjectDelegates::PostLoadMapWithWorld.AddStatic(&OnPostLoadMap);
		FCoreDelegates::OnEndFrame.AddStatic(&OnEndFrame);
		// After GEngine->Init (its view extensions) and before GEngine->Start loads the first map and captures its sky
		FCoreDelegates::GetOnPostEngineInit().AddLambda([]()
		{
			GCaptureShadowsExtension = FSceneViewExtensions::NewExtension<FCaptureShadowsExtension>();
		});
	});
}

#endif // PLATFORM_WASM
