// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "PixelCaptureInputFrameI420.h"
#include "PixelCaptureBufferFormat.h"

FPixelCaptureInputFrameI420::FPixelCaptureInputFrameI420(TSharedPtr<FPixelCaptureBufferI420> Buffer, TSharedPtr<FPixelCaptureUserData> UserData)
	: IPixelCaptureInputFrame(UserData)
	, I420Buffer(Buffer)
{
}

int32 FPixelCaptureInputFrameI420::GetType() const
{
	return I420Buffer->GetFormat();
}

int32 FPixelCaptureInputFrameI420::GetWidth() const
{
	return I420Buffer->GetWidth();
}

int32 FPixelCaptureInputFrameI420::GetHeight() const
{
	return I420Buffer->GetHeight();
}

TSharedPtr<FPixelCaptureBufferI420> FPixelCaptureInputFrameI420::GetBuffer() const
{
	return I420Buffer;
}
