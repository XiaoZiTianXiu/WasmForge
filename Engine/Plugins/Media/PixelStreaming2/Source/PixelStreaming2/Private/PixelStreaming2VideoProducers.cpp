// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "PixelStreaming2VideoProducers.h"

#include "VideoProducerBackBuffer.h"
#include "VideoProducerRenderTarget.h"
#include "VideoProducerPIEViewport.h"

namespace UE::PixelStreaming2
{
    TSharedPtr<IPixelStreaming2VideoProducer> CreateVideoProducerBackBuffer()
    {
        return FVideoProducerBackBuffer::Create();
    }

    TSharedPtr<IPixelStreaming2VideoProducer> CreateVideoProducerRenderTarget(UTextureRenderTarget2D* Target)
    {
        return FVideoProducerRenderTarget::Create(Target);
    }

    TSharedPtr<IPixelStreaming2VideoProducer> CreateVideoProducerPIEViewport()
    {
        return FVideoProducerPIEViewport::Create();
    }
}