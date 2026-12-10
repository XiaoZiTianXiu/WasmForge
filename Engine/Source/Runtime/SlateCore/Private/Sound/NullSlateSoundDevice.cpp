// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Sound/NullSlateSoundDevice.h"

void FNullSlateSoundDevice::PlaySound(const FSlateSound&, int32) const
{
}

float FNullSlateSoundDevice::GetSoundDuration(const FSlateSound& Sound) const
{
	return 0.0f;
}

FNullSlateSoundDevice::~FNullSlateSoundDevice()
{
}
