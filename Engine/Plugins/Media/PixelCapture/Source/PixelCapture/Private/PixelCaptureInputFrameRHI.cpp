// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "PixelCaptureInputFrameRHI.h"
#include "PixelCaptureBufferFormat.h"

FPixelCaptureInputFrameRHI::FPixelCaptureInputFrameRHI(FTextureRHIRef InFrameTexture, TSharedPtr<FPixelCaptureUserData> UserData)
	: IPixelCaptureInputFrame(UserData)
	, FrameTexture(InFrameTexture)
{
}

int32 FPixelCaptureInputFrameRHI::GetType() const
{
	return static_cast<int32>(PixelCaptureBufferFormat::FORMAT_RHI);
}

int32 FPixelCaptureInputFrameRHI::GetWidth() const
{
	return FrameTexture->GetDesc().Extent.X;
}

int32 FPixelCaptureInputFrameRHI::GetHeight() const
{
	return FrameTexture->GetDesc().Extent.Y;
}