// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

#include "RemoteControlCommon.generated.h"

UENUM()
namespace ERCProtocolBinding
{
	enum Op : int
	{
		Added,

		Removed
	};
}

UENUM()
enum class ERCMask : uint8
{
	NoMask = 0x00,

	MaskA = 0x01,

	MaskB = 0x02,

	MaskC = 0x04,

	MaskD = 0x08,
};

/** Mask for all remote control masking flags */
#define RC_AllMasks (ERCMask)0xFF // All masks, used mainly for initialization

ENUM_CLASS_FLAGS(ERCMask);
