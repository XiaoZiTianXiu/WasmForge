// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "DisplayClusterViewportFrameStatsViewExtension.h"
#include "DisplayClusterSceneViewExtensions.h"

#include "Render/Viewport/DisplayClusterViewportManager.h"
#include "Render/Viewport/DisplayClusterViewport.h"
#include "Render/Viewport/DisplayClusterViewportManagerProxy.h"

#include "IDisplayClusterShaders.h"

#include "Misc/App.h"
#include "Misc/Timecode.h"
#include "SceneView.h"
#include "ScreenPass.h"
#include "PostProcess/PostProcessMaterialInputs.h"


int32 GDisplayClusterShowFrameStats = 0;
static FAutoConsoleVariableRef CVarDisplayClusterShowFrameStats(
	TEXT("DC.Stats.Frame"),
	GDisplayClusterShowFrameStats,
	TEXT("Show frame stats (timecode, frame number) in a repeating pattern."),
	ECVF_RenderThreadSafe
);


///////////////////////////////////////////////////////////////////////////////////////
// FDisplayClusterViewportFrameStatsViewExtension
///////////////////////////////////////////////////////////////////////////////////////
FDisplayClusterViewportFrameStatsViewExtension::FDisplayClusterViewportFrameStatsViewExtension(const FAutoRegister& AutoRegister, const TSharedRef<FDisplayClusterViewportConfiguration, ESPMode::ThreadSafe>& InConfiguration)
	: FSceneViewExtensionBase(AutoRegister)
	, Configuration(InConfiguration)
{ }

void FDisplayClusterViewportFrameStatsViewExtension::SubscribeToPostProcessingPass(EPostProcessingPass PassId, const FSceneView& View, FAfterPassCallbackDelegateArray& InOutPassCallbacks, bool bIsPassEnabled)
{
	if (IsActive() && PassId == EPostProcessingPass::Tonemap)
	{
		InOutPassCallbacks.Add(FAfterPassCallbackDelegate::CreateRaw(this, &FDisplayClusterViewportFrameStatsViewExtension::PostProcessPassAfterTonemap_RenderThread));
	}
}

void FDisplayClusterViewportFrameStatsViewExtension::BeginRenderViewFamily(FSceneViewFamily& InViewFamily)
{
	if (IsActive())
	{
		const FTimecode GameThreadTimecode = FApp::GetTimecode();

		// Local lambda copy prevents race condition from further game thread updates before rendering.
		ENQUEUE_RENDER_COMMAND(DCFrameTimeCode)(
		[CurrentTimecode = GameThreadTimecode, WeakThis = AsWeak()](FRHICommandListImmediate& RHICmdList)
		{
			const TSharedPtr<FDisplayClusterViewportFrameStatsViewExtension> DCSVE = StaticCastSharedPtr<FDisplayClusterViewportFrameStatsViewExtension>(WeakThis.Pin());
			if (DCSVE.IsValid())
			{
				DCSVE->EncodedTimecode_RenderThread = (static_cast<uint8>(CurrentTimecode.Hours) << 24u) | (static_cast<uint8>(CurrentTimecode.Minutes) << 16u) | (static_cast<uint8>(CurrentTimecode.Seconds) << 8u) | static_cast<uint8>(CurrentTimecode.Frames);
			}
		});
	}
}

FScreenPassTexture FDisplayClusterViewportFrameStatsViewExtension::PostProcessPassAfterTonemap_RenderThread(FRDGBuilder& GraphBuilder, const FSceneView& View, const FPostProcessMaterialInputs& Inputs)
{
	// The shaders and the RDG passes that draw the stats live in the DisplayClusterShaders module.
	return IDisplayClusterShaders::Get().PostProcessPassAfterTonemap_RenderThread(GraphBuilder, View, Inputs, EncodedTimecode_RenderThread);
}

bool FDisplayClusterViewportFrameStatsViewExtension::IsActiveThisFrame_Internal(const FSceneViewExtensionContext& Context) const
{
	if (IsActive())
	{
		static const FDisplayClusterSceneViewExtensionContext DCViewExtensionContext;
		if (Context.IsA(MoveTempIfPossible(DCViewExtensionContext)))
		{
			const FDisplayClusterSceneViewExtensionContext& DisplayContext = static_cast<const FDisplayClusterSceneViewExtensionContext&>(Context);
			if (DisplayContext.IsSameDisplayClusterViewportConfiguration(Configuration))
			{
				// Apply only for DC viewports
				return true;
			}
		}
	}

	return false;
}

bool FDisplayClusterViewportFrameStatsViewExtension::IsActive() const
{
	// VE is active as long as the viewport manager proxy still exists.
	return Configuration->Proxy->GetViewportManagerProxyImpl() != nullptr && GDisplayClusterShowFrameStats > 0;
}
