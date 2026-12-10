// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MetalRHIVisionOSBridge.h"

#if PLATFORM_VISIONOS

#include "MetalRHIPrivate.h"
#include "MetalDynamicRHI.h"

DEFINE_LOG_CATEGORY(LogMetalVisionOS);

void MetalRHIVisionOS::PresentImmersive(const MetalRHIVisionOS::PresentImmersiveParams& Params)
{
	FMetalRHICommandContext* RHICommandContext = static_cast<FMetalRHICommandContext*>(Params.RHICommandContext);
	check(RHICommandContext);
	check(RHICommandContext->CustomPresentViewport);

	FMetalViewport* Viewport = ResourceCast(RHICommandContext->CustomPresentViewport);
	check(Viewport);
	
	Viewport->PresentImmersive(Params);
}
#endif // PLATFORM_VISIONOS
