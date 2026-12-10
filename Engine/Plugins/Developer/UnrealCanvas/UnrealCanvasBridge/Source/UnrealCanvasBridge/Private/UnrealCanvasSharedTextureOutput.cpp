// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UnrealCanvasSharedTextureOutput.h"

#include "HAL/PlatformProcess.h"
#include "Misc/Guid.h"

#if WITH_UNREALCANVAS_SHARED_MEMORY_MEDIA
#include "CoreGlobals.h"
#include "DynamicRHI.h"
#include "GlobalShader.h"
#include "HAL/IConsoleManager.h"
#include "HAL/PlatformTime.h"
#include "MediaCapture.h"
#include "RenderGraphBuilder.h"
#include "RenderGraphResources.h"
#include "RenderGraphUtils.h"
#include "RenderingThread.h"
#include "SharedMemoryMediaOutput.h"
#include "UObject/Package.h"
#include "UnrealCanvasBridgeModule.h"
#endif

FUnrealCanvasSharedTextureOutput::FUnrealCanvasSharedTextureOutput() = default;

FUnrealCanvasSharedTextureOutput::~FUnrealCanvasSharedTextureOutput() = default;

FString FUnrealCanvasSharedTextureOutput::MakeProcessUniqueName(const TCHAR* Kind)
{
	static const FString Salt = FGuid::NewGuid().ToString(EGuidFormats::Base36Encoded);
	return FString::Printf(TEXT("%s.%u.%s"), Kind, FPlatformProcess::GetCurrentProcessId(), *Salt);
}

#if WITH_UNREALCANVAS_SHARED_MEMORY_MEDIA

namespace UE::UnrealCanvasSharedTextureOutput::Private
{
	/** RGBA8 is read as 10-bit by older SharedMemoryMedia players; BGRA8 reads right in all of them. */
	static constexpr EPixelFormat SharedPixelFormat = PF_B8G8R8A8;

	/** How long a capture that failed waits before it starts again at the same size. */
	static constexpr double CaptureRetrySeconds = 2.0;

	static TAutoConsoleVariable<bool> CVarCrossGpu(
		TEXT("UnrealCanvas.Viewport.SharedMemoryCrossGpu"), false,
		TEXT("Share the viewport stream's and the window shares' frames in cross-adapter textures, for a receiver on another ")
		TEXT("GPU. Off keeps the GPU's own texture layout, which is faster but needs both processes on the same GPU. Read when ")
		TEXT("publishing starts."));

	static const TCHAR* LexToString(EMediaCaptureState State)
	{
		switch (State)
		{
		case EMediaCaptureState::Error:
			return TEXT("failed");
		case EMediaCaptureState::Capturing:
			return TEXT("capturing");
		case EMediaCaptureState::Preparing:
			return TEXT("preparing");
		case EMediaCaptureState::StopRequested:
			return TEXT("stopping");
		default:
			return TEXT("stopped");
		}
	}
}

bool FUnrealCanvasSharedTextureOutput::IsSupported()
{
	if (!GDynamicRHI)
	{
		return false;
	}
	const ERHIInterfaceType Type = RHIGetInterfaceType();
	return Type == ERHIInterfaceType::D3D12 || Type == ERHIInterfaceType::Vulkan || Type == ERHIInterfaceType::Metal;
}

void FUnrealCanvasSharedTextureOutput::Start(const FString& InUniqueName)
{
	using namespace UE::UnrealCanvasSharedTextureOutput::Private;

	const bool bCrossGpu = CVarCrossGpu.GetValueOnGameThread();
	// A restart that publishes again under the same name keeps the capture, so receivers keep their textures.
	if (bStarted && InUniqueName == UniqueName && Output->bCrossGpu == bCrossGpu)
	{
		return;
	}

	Stop();

	if (!Output.IsValid())
	{
		Output.Reset(NewObject<USharedMemoryMediaOutput>(GetTransientPackage(), NAME_None, RF_Transient));
		// The frames are opaque and receivers draw them blended: inverted, they would draw nothing.
		Output->bInvertAlpha = false;
		// A viewer that is throttled, hidden or closed must never slow this editor down.
		Output->bWaitForReceivers = false;
		Capture.Reset(Output->CreateMediaCapture());
	}

	// Both are read when the capture starts, at the first frame.
	UniqueName = InUniqueName;
	Output->UniqueName = UniqueName;
	Output->bCrossGpu = bCrossGpu;

	bStarted = true;
	CaptureSize.store(FIntPoint::ZeroValue);
	FrameSize.store(FIntPoint::ZeroValue);
	FailedSize = FIntPoint::ZeroValue;

	UE_LOGF(LogUnrealCanvasBridge, Log, "[UnrealCanvasSharedTextureOutput] Sharing frames as '%ls' (cross-GPU %ls)",
		*UniqueName, Output->bCrossGpu ? TEXT("on") : TEXT("off"));
}

void FUnrealCanvasSharedTextureOutput::Stop()
{
	if (!bStarted)
	{
		return;
	}

	// First, so a frame the render thread is given from here on is dropped; one already on its way finishes in the flush.
	CaptureSize.store(FIntPoint::ZeroValue, std::memory_order_release);
	FlushRenderingCommands();

	Capture->StopCapture(false);
	bStarted = false;
	FrameSize.store(FIntPoint::ZeroValue);

	UE_LOGF(LogUnrealCanvasBridge, Log, "[UnrealCanvasSharedTextureOutput] Stopped sharing '%ls'", *UniqueName);
}

void FUnrealCanvasSharedTextureOutput::Tick()
{
	using namespace UE::UnrealCanvasSharedTextureOutput::Private;

	if (!bStarted)
	{
		return;
	}

	const FIntPoint Size = FrameSize.load(std::memory_order_relaxed);
	const double Now = FPlatformTime::Seconds();
	// A capture that went into error (a shared texture it could not make) takes no more frames: it is started
	// again, as one that failed to start is, after a pause.
	if (Size == CaptureSize.load(std::memory_order_relaxed) && Capture->GetState() == EMediaCaptureState::Error)
	{
		UE_LOGF(LogUnrealCanvasBridge, Warning, "[UnrealCanvasSharedTextureOutput] '%ls' capture failed at %dx%d", *UniqueName, Size.X, Size.Y);
		CaptureSize.store(FIntPoint::ZeroValue, std::memory_order_release);
		FailedSize = Size;
		FailedAt = Now;
	}
	if (Size.X <= 0 || Size.Y <= 0 || Size == CaptureSize.load(std::memory_order_relaxed)
		|| (Size == FailedSize && Now - FailedAt < CaptureRetrySeconds))
	{
		return;
	}
	const bool bRetry = Size == FailedSize;

	FRHICaptureResourceDescription Description;
	Description.ResourceSize = Size;
	Description.PixelFormat = SharedPixelFormat;

	FMediaCaptureOptions Options;
	// MediaCapture skips frames while Slate throttles expensive tasks, which is during menus and drags: the moments a
	// shared window changes most. The sources here are drawn anyway, so the skipping protects nothing.
	Options.bSkipFrameWhenRunningExpensiveTasks = false;
	Options.OverrunAction = EMediaCaptureOverrunAction::Skip;

	// The shared textures have the frame's size, so a new size is a new capture, under new texture names that
	// receivers pick up on their own. Frames of the new size are dropped until it runs.
	if (Capture->CaptureRHITexture(Description, Options))
	{
		CaptureGeneration.fetch_add(1, std::memory_order_release);
		CaptureSize.store(Size, std::memory_order_release);
		FailedSize = FIntPoint::ZeroValue;
		UE_LOGF(LogUnrealCanvasBridge, Log, "[UnrealCanvasSharedTextureOutput] '%ls' frames are %dx%d", *UniqueName, Size.X, Size.Y);
	}
	else
	{
		CaptureSize.store(FIntPoint::ZeroValue, std::memory_order_release);
		FailedSize = Size;
		FailedAt = Now;
		UE_CLOGF(!bRetry, LogUnrealCanvasBridge, Warning, "[UnrealCanvasSharedTextureOutput] Could not share %dx%d frames as '%ls'",
			Size.X, Size.Y, *UniqueName);
	}
}

bool FUnrealCanvasSharedTextureOutput::IsPublishing() const
{
	return bStarted && FailedSize == FIntPoint::ZeroValue;
}

bool FUnrealCanvasSharedTextureOutput::Publish_RenderThread(FRDGBuilder& GraphBuilder, FRDGTexture* Texture)
{
	using namespace UE::UnrealCanvasSharedTextureOutput::Private;

	const FIntPoint Size = Texture->Desc.Extent;
	FrameSize.store(Size, std::memory_order_relaxed);
	if (!Capture.IsValid() || Size != CaptureSize.load(std::memory_order_acquire) || LastPublishedFrame == GFrameCounterRenderThread)
	{
		return false;
	}
	// Set before the capture is tried: a second try in the same frame would be refused with a warning.
	LastPublishedFrame = GFrameCounterRenderThread;
	const uint32 Generation = CaptureGeneration.load(std::memory_order_acquire);

	// The frames hold display-encoded color in a texture not marked sRGB, which receivers would read as linear and show
	// paler. A bitwise copy into a texture marked sRGB shares the same values marked sRGB.
	FRDGTextureRef SrgbTexture = GraphBuilder.CreateTexture(
		FRDGTextureDesc::Create2D(Size, Texture->Desc.Format, FClearValueBinding::Black, TexCreate_ShaderResource | TexCreate_SRGB),
		TEXT("UnrealCanvasSharedTextureSrgb"));
	AddCopyTexturePass(GraphBuilder, Texture, SrgbTexture);

	FRDGTextureRef SharedTexture = SrgbTexture;
	if (Texture->Desc.Format != SharedPixelFormat)
	{
		// A draw that decodes and encodes again changes the format and keeps the values.
		SharedTexture = GraphBuilder.CreateTexture(
			FRDGTextureDesc::Create2D(Size, SharedPixelFormat, FClearValueBinding::Black, TexCreate_RenderTargetable | TexCreate_ShaderResource | TexCreate_SRGB),
			TEXT("UnrealCanvasSharedTextureBgra"));
		AddDrawTexturePass(GraphBuilder, GetGlobalShaderMap(GMaxRHIShaderPlatform), SrgbTexture, SharedTexture, FRDGDrawTextureInfo());
	}
	// A capture that refused the frame (it is restarting) still wants one, so WantsFrame_RenderThread keeps asking.
	const bool bAccepted = Capture->TryCaptureImmediate_RenderThread(GraphBuilder, SharedTexture);
	if (bAccepted)
	{
		PublishedGeneration = Generation;
	}
	return bAccepted;
}

bool FUnrealCanvasSharedTextureOutput::WantsFrame_RenderThread() const
{
	const FIntPoint Capturing = CaptureSize.load(std::memory_order_acquire);
	return Capturing == FIntPoint::ZeroValue || Capturing != FrameSize.load(std::memory_order_relaxed)
		|| PublishedGeneration != CaptureGeneration.load(std::memory_order_acquire);
}

FString FUnrealCanvasSharedTextureOutput::Describe() const
{
	using namespace UE::UnrealCanvasSharedTextureOutput::Private;

	if (!bStarted)
	{
		return TEXT("not publishing");
	}
	const FIntPoint Capturing = CaptureSize.load(std::memory_order_relaxed);
	const FIntPoint Frames = FrameSize.load(std::memory_order_relaxed);
	if (Capturing == FIntPoint::ZeroValue)
	{
		return FailedSize != FIntPoint::ZeroValue
			? FString::Printf(TEXT("'%s' failed at %dx%d, retried every %.0f s"), *UniqueName, FailedSize.X, FailedSize.Y, CaptureRetrySeconds)
			: FString::Printf(TEXT("'%s' waiting for a frame"), *UniqueName);
	}
	return FString::Printf(TEXT("'%s' %s at %dx%d (latest frame %dx%d)"), *UniqueName, LexToString(Capture->GetState()),
		Capturing.X, Capturing.Y, Frames.X, Frames.Y);
}

#else // WITH_UNREALCANVAS_SHARED_MEMORY_MEDIA

bool FUnrealCanvasSharedTextureOutput::IsSupported()
{
	return false;
}

void FUnrealCanvasSharedTextureOutput::Start(const FString& InUniqueName)
{
}

void FUnrealCanvasSharedTextureOutput::Stop()
{
}

void FUnrealCanvasSharedTextureOutput::Tick()
{
}

bool FUnrealCanvasSharedTextureOutput::IsPublishing() const
{
	return false;
}

bool FUnrealCanvasSharedTextureOutput::Publish_RenderThread(FRDGBuilder& GraphBuilder, FRDGTexture* Texture)
{
	return false;
}

bool FUnrealCanvasSharedTextureOutput::WantsFrame_RenderThread() const
{
	return false;
}

FString FUnrealCanvasSharedTextureOutput::Describe() const
{
	return TEXT("not built with SharedMemoryMedia");
}

#endif // WITH_UNREALCANVAS_SHARED_MEMORY_MEDIA
