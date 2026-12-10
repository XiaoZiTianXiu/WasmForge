// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "CoreMinimal.h"

struct FSlateSound;

/** Interface that Slate uses to play sounds. */
class ISlateSoundDevice
{
public:
	/** Play the sound resource within the given Slate sound object */
	virtual void PlaySound(const FSlateSound& Sound, int32 UserIndex = 0) const = 0;

	/** @return The duration of the given sound resource */
	virtual float GetSoundDuration(const FSlateSound& Sound) const = 0;

	/** Virtual destructor: because it is an interface / pure virtual base class. */
	virtual ~ISlateSoundDevice()= default;
};
