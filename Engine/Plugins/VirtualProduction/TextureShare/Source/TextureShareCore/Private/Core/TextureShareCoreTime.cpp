// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Core/TextureShareCoreTime.h"
#include "Windows/WindowsHWrapper.h"

//////////////////////////////////////////////////////////////////////////////////////////////
uint64 FTextureShareCoreTime::InitCycles64 = 0;
uint64 FTextureShareCoreTime::Cycle64PerSecond = 0;

//////////////////////////////////////////////////////////////////////////////////////////////
// FTextureShareCoreTime
//////////////////////////////////////////////////////////////////////////////////////////////
void FTextureShareCoreTime::InitTiming()
{
	LARGE_INTEGER Frequency;
	verify(QueryPerformanceFrequency(&Frequency));

	Cycle64PerSecond = Frequency.QuadPart;
}
