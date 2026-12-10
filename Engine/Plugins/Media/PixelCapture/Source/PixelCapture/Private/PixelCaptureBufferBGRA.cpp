// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "PixelCaptureBufferBGRA.h"

namespace
{
	int CalcBGRASize(int Width, int Height)
	{
		return Width * Height * 4; // 4 bytes per pixel for BGRA
	}
}

FPixelCaptureBufferBGRA::FPixelCaptureBufferBGRA(int InWidth, int InHeight)
	: Width(InWidth)
	, Height(InHeight)
{
	Data.SetNum(CalcBGRASize(Width, Height));
}

const uint8_t* FPixelCaptureBufferBGRA::GetData() const
{
	return Data.GetData();
}

uint8_t* FPixelCaptureBufferBGRA::GetMutableData()
{
	return Data.GetData();
}