// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreTypes.h"
#include "IPixelStreaming2VideoProducer.h"
#include "TextureResource.h"

#define UE_API PIXELSTREAMING2_API

namespace UE::PixelStreaming2
{
    UE_API TSharedPtr<IPixelStreaming2VideoProducer> CreateVideoProducerBackBuffer();
    UE_API TSharedPtr<IPixelStreaming2VideoProducer> CreateVideoProducerRenderTarget(UTextureRenderTarget2D* Target);
    UE_API TSharedPtr<IPixelStreaming2VideoProducer> CreateVideoProducerPIEViewport();
}

#undef UE_API