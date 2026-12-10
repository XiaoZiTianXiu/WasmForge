// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UnrealCanvasViewportSharedOutput.h"

#if WITH_UNREALCANVAS_SHARED_MEMORY_MEDIA
#include "RenderGraphResources.h"
#include "SceneCaptureService.h"
#include "UnrealCanvasGBufferCapture.h"
#endif

FUnrealCanvasViewportSharedOutput::FUnrealCanvasViewportSharedOutput() = default;

FUnrealCanvasViewportSharedOutput::~FUnrealCanvasViewportSharedOutput() = default;

FString FUnrealCanvasViewportSharedOutput::GetDefaultUniqueName()
{
	return FUnrealCanvasSharedTextureOutput::MakeProcessUniqueName(TEXT("UnrealCanvasViewport"));
}

#if WITH_UNREALCANVAS_SHARED_MEMORY_MEDIA

void FUnrealCanvasViewportSharedOutput::Start(const FString& InUniqueName)
{
	const bool bWasStarted = Output.IsStarted();
	Output.Start(InUniqueName);
	if (bWasStarted)
	{
		return;
	}
	FSceneCaptureService::Get().SetColorSink(MakeShared<FUnrealCanvasGBufferCapture::FColorSink, ESPMode::ThreadSafe>(
		[WeakThis = AsWeak()](FRDGBuilder& GraphBuilder, FRDGTextureRef ColorTexture)
		{
			if (const TSharedPtr<FUnrealCanvasViewportSharedOutput, ESPMode::ThreadSafe> This = WeakThis.Pin())
			{
				This->Output.Publish_RenderThread(GraphBuilder, ColorTexture);
			}
		}));
}

void FUnrealCanvasViewportSharedOutput::Stop()
{
	if (!Output.IsStarted())
	{
		return;
	}
	FSceneCaptureService::Get().SetColorSink(nullptr);
	Output.Stop();
}

#else // WITH_UNREALCANVAS_SHARED_MEMORY_MEDIA

void FUnrealCanvasViewportSharedOutput::Start(const FString& InUniqueName)
{
}

void FUnrealCanvasViewportSharedOutput::Stop()
{
}

#endif // WITH_UNREALCANVAS_SHARED_MEMORY_MEDIA
