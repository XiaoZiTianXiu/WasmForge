// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "XRRenderTargetManager.h"
#include "Slate/SceneViewport.h"
#include "Widgets/SViewport.h"
#include "IHeadMountedDisplay.h"
#include "IXRTrackingSystem.h"
#include "Engine/Engine.h"
#include "RenderUtils.h"
#include "XRRenderBridge.h"

void FXRRenderTargetManager::CalculateRenderTargetSize(const class FViewport& Viewport, uint32& InOutSizeX, uint32& InOutSizeY)
{
	check(IsInGameThread() || IsInRenderingThread());

	if (GEngine && GEngine->XRSystem.IsValid())
	{
		IHeadMountedDisplay* const HMDDevice = GEngine->XRSystem->GetHMDDevice();
		if (HMDDevice)
		{
			const FIntPoint IdealRenderTargetSize = HMDDevice->GetIdealRenderTargetSize();
			const float PixelDensity = HMDDevice->GetPixelDenity();
			InOutSizeX = FMath::CeilToInt(IdealRenderTargetSize.X * PixelDensity);
			InOutSizeY = FMath::CeilToInt(IdealRenderTargetSize.Y * PixelDensity);
			check(InOutSizeX != 0 && InOutSizeY != 0);
		}
	}
}

bool FXRRenderTargetManager::NeedReAllocateViewportRenderTarget(const FViewport& Viewport)
{
	check(IsInGameThread());

	if (!ShouldUseSeparateRenderTarget()) // or should this be a check instead, as it is only called when ShouldUseSeparateRenderTarget() returns true?
	{
		return false;
	}

	const FIntPoint ViewportSize = Viewport.GetSizeXY();
	const FIntPoint RenderTargetSize = Viewport.GetRenderTargetTextureSizeXY();

	uint32 NewSizeX = ViewportSize.X;
	uint32 NewSizeY = ViewportSize.Y;
	CalculateRenderTargetSize(Viewport, NewSizeX, NewSizeY);

	return (NewSizeX != RenderTargetSize.X || NewSizeY != RenderTargetSize.Y);
}

