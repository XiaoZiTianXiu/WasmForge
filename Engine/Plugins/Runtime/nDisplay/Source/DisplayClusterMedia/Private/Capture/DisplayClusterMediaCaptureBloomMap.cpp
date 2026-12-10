// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Capture/DisplayClusterMediaCaptureBloomMap.h"

#include "DisplayClusterMediaLog.h"

#include "Components/DisplayClusterICVFXCameraComponent.h"
#include "DisplayClusterConfigurationTypes.h"
#include "DisplayClusterConfigurationTypes_Bloom.h"
#include "DisplayClusterRootActor.h"
#include "Game/IDisplayClusterGameManager.h"
#include "IDisplayCluster.h"
#include "IDisplayClusterCallbacks.h"
#include "IDisplayClusterShaders.h"

#include "MediaOutput.h"
#include "RenderGraphBuilder.h"
#include "RenderGraphUtils.h"
#include "RenderingThread.h"


FDisplayClusterMediaCaptureBloomMap::FDisplayClusterMediaCaptureBloomMap(
	const FString& InMediaId,
	const FString& InClusterNodeId,
	const FDisplayClusterConfiguration_BloomSettings& InBloomSettings,
	const FString& InCameraId,
	const TSharedRef<UE::DisplayCluster::Bloom::FMapRenderer, ESPMode::ThreadSafe>& InMapRenderer,
	UMediaOutput* InMediaOutput,
	UDisplayClusterMediaOutputSynchronizationPolicy* InSyncPolicy
)
	: FDisplayClusterMediaCaptureBase(InMediaId, InClusterNodeId, InMediaOutput, InSyncPolicy)
	, CameraId(InCameraId)
	, MapSize(InBloomSettings.GetMapSize())
	, CaptureSize(InBloomSettings.GetCaptureSize())
	, TemporalFrames(InBloomSettings.GetTemporalFrames())
	, bEncodePQ(InBloomSettings.Encoding == EDisplayClusterConfigurationBloomMapEncoding::PQ)
	, TransportScale(InBloomSettings.GetTransportScale())
	, MapRenderer(InMapRenderer)
{
	// A video format of fixed size gets the faces at its top-left, unscaled; the receivers know where they are.
	const FIntPoint FacesSize(3 * MapSize, 2 * MapSize);
	const FIntPoint RequestedSize = InMediaOutput ? InMediaOutput->GetRequestedSize() : FIntPoint::ZeroValue;
	if (RequestedSize.X > 0 && RequestedSize.Y > 0)
	{
		ImageSize = RequestedSize;
		if (RequestedSize.X < FacesSize.X || RequestedSize.Y < FacesSize.Y)
		{
			bFacesFit = false;
			UE_LOGF(LogDisplayClusterMedia, Warning, "Bloom map '%ls': the media output's %dx%d is smaller than the map's six faces (%dx%d), so the map is not sent. Use a smaller Map Size or a larger output.",
				*GetMediaId(), RequestedSize.X, RequestedSize.Y, FacesSize.X, FacesSize.Y);
		}
	}
	else
	{
		ImageSize = FacesSize;
	}
}

FDisplayClusterMediaCaptureBloomMap::~FDisplayClusterMediaCaptureBloomMap()
{
	IDisplayCluster::Get().GetCallbacks().OnDisplayClusterPostTick().Remove(PostTickHandle);
}

bool FDisplayClusterMediaCaptureBloomMap::StartCapture()
{
	const bool bStarted = FDisplayClusterMediaCaptureBase::StartCapture();

	// The media capture restarts itself after a failure, so the map keeps being rendered either way.
	if (!PostTickHandle.IsValid())
	{
		PostTickHandle = IDisplayCluster::Get().GetCallbacks().OnDisplayClusterPostTick().AddRaw(this, &FDisplayClusterMediaCaptureBloomMap::RenderMap);
	}

	UE_LOGF(LogDisplayClusterMedia, Log, "Bloom map '%ls': map %d (capture %d, %d frames), %ls, transport scale %g, image %dx%d.",
		*GetMediaId(), MapSize, CaptureSize, TemporalFrames, bEncodePQ ? TEXT("PQ") : TEXT("linear"), TransportScale, ImageSize.X, ImageSize.Y);

	return bStarted;
}

void FDisplayClusterMediaCaptureBloomMap::StopCapture()
{
	IDisplayCluster::Get().GetCallbacks().OnDisplayClusterPostTick().Remove(PostTickHandle);
	PostTickHandle.Reset();
	MapRenderer->Release_GameThread();

	FDisplayClusterMediaCaptureBase::StopCapture();
}

FIntPoint FDisplayClusterMediaCaptureBloomMap::GetCaptureSize() const
{
	return ImageSize;
}

bool FDisplayClusterMediaCaptureBloomMap::ShouldEncodePQ_RenderThread() const
{
	return bEncodePQ;
}

void FDisplayClusterMediaCaptureBloomMap::RenderMap()
{
	// A media output that could not make a capture is not retried, and one too small for the faces cannot send them.
	if (!bFacesFit || !GetMediaCapture())
	{
		return;
	}

	ADisplayClusterRootActor* RootActor = IDisplayCluster::Get().GetGameMgr()->GetRootActor();
	const UDisplayClusterConfigurationData* ConfigData = RootActor ? RootActor->GetConfigData() : nullptr;
	if (!ConfigData)
	{
		return;
	}

	const FDisplayClusterConfiguration_BloomSettings& BloomSettings = ConfigData->StageSettings.BloomSettings;
	UDisplayClusterICVFXCameraComponent* Camera = CameraId.IsEmpty() ? nullptr : RootActor->GetComponentByName<UDisplayClusterICVFXCameraComponent>(CameraId);

	// The render nodes read a camera's map on the frames after this sends one.
	const bool bSendsMap = CameraId.IsEmpty() ? BloomSettings.bEnabled : Camera && UE::DisplayCluster::Bloom::IsCameraMapSent(*RootActor, *Camera);
	if (!bSendsMap)
	{
		MapRenderer->Release_GameThread();
		return;
	}

	UE::DisplayCluster::Bloom::FMapCaptureFrame Frame;
	const bool bCaptured = Camera
		? MapRenderer->RenderCameraCapture_GameThread(*RootActor, *Camera, CaptureSize, TemporalFrames, Frame)
		: MapRenderer->RenderCapture_GameThread(*RootActor, BloomSettings.ViewPoint, CaptureSize, TemporalFrames, Frame);
	if (!bCaptured)
	{
		UE_LOGF(LogDisplayClusterMedia, Verbose, "Bloom map '%ls': no capture this frame.", *GetMediaId());
		return;
	}

	ENQUEUE_RENDER_COMMAND(DisplayClusterMediaBloomMapExport)(
		[This = StaticCastSharedRef<FDisplayClusterMediaCaptureBloomMap>(AsShared()), Frame](FRHICommandListImmediate& RHICmdList)
		{
			This->ExportMap_RenderThread(RHICmdList, Frame);
		});
}

void FDisplayClusterMediaCaptureBloomMap::ExportMap_RenderThread(FRHICommandListImmediate& RHICmdList, const UE::DisplayCluster::Bloom::FMapCaptureFrame& Frame)
{
	FRDGBuilder GraphBuilder(RHICmdList, RDG_EVENT_NAME("nDisplay.Bloom.MapExport"));

	int32 NumFrames = 0;
	if (FRDGTextureRef History = MapRenderer->AddToHistory_RenderThread(GraphBuilder, Frame, MapSize, NumFrames))
	{
		FRDGTextureRef Image = GraphBuilder.CreateTexture(
			FRDGTextureDesc::Create2D(ImageSize, PF_FloatRGBA, FClearValueBinding::Black, TexCreate_ShaderResource | TexCreate_UAV | TexCreate_RenderTargetable),
			TEXT("nDisplay.Bloom.MapImage"));

		if (ImageSize != FIntPoint(3 * MapSize, 2 * MapSize))
		{
			AddClearUAVPass(GraphBuilder, GraphBuilder.CreateUAV(Image), FLinearColor::Black);
		}

		IDisplayClusterShaders::Get().AddBloomMapPackPass(GraphBuilder, History, NumFrames, TransportScale, Image);

		ExportMediaData_RenderThread(GraphBuilder, { Image, FIntRect(FIntPoint::ZeroValue, ImageSize) });
	}

	GraphBuilder.Execute();
}
