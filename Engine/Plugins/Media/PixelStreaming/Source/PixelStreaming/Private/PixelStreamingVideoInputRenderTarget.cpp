// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#include "PixelStreamingVideoInputRenderTarget.h"
#include "PixelStreamingVideoInputRHI.h"
#include "TextureResource.h"
#include "Engine/TextureRenderTarget2D.h"
#include "PixelCaptureInputFrameRHI.h"

TSharedPtr<FPixelStreamingVideoInputRenderTarget> FPixelStreamingVideoInputRenderTarget::Create(UTextureRenderTarget2D* Target)
{
	return TSharedPtr<FPixelStreamingVideoInputRenderTarget>(new FPixelStreamingVideoInputRenderTarget(Target));
}

FPixelStreamingVideoInputRenderTarget::~FPixelStreamingVideoInputRenderTarget()
{
	FCoreDelegates::OnEndFrameRT.Remove(DelegateHandle);
}

FPixelStreamingVideoInputRenderTarget::FPixelStreamingVideoInputRenderTarget(UTextureRenderTarget2D* InTarget)
	: Target(InTarget)
	, DelegateHandle(FCoreDelegates::OnEndFrameRT.AddRaw(this, &FPixelStreamingVideoInputRenderTarget::OnEndFrameRenderThread))
{
}

void FPixelStreamingVideoInputRenderTarget::OnEndFrameRenderThread()
{
	if (Target)
	{
		if (FTextureRHIRef Texture = Target->GetResource()->GetTexture2DRHI())
		{
			OnFrame(FPixelCaptureInputFrameRHI(Texture));
		}
	}
}

FString FPixelStreamingVideoInputRenderTarget::ToString()
{
	return TEXT("a Render Target");
}