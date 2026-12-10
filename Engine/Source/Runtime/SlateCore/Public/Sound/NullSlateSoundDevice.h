// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "HAL/Platform.h"
#include "Sound/ISlateSoundDevice.h"

struct FSlateSound;

/** Silent implementation of ISlateSoundDevice; it plays nothing. */
class FNullSlateSoundDevice : public ISlateSoundDevice
{
public:
	SLATECORE_API virtual void PlaySound(const FSlateSound&, int32) const override;
	SLATECORE_API virtual float GetSoundDuration(const FSlateSound& Sound) const override;
	SLATECORE_API virtual ~FNullSlateSoundDevice();
};
