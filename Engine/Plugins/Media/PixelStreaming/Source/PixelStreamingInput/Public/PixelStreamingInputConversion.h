// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Map.h"
#include "InputCoreTypes.h"
#include "PixelStreamingHMDEnums.h"
#include "PixelStreamingInputEnums.h"
#include "GenericPlatform/GenericApplicationMessageHandler.h"

struct PIXELSTREAMINGINPUT_API FPixelStreamingInputConverter
{
public:
	static TMap<TTuple<EPixelStreamingXRSystem, EControllerHand, uint8, EPixelStreamingInputAction>, FKey> XRInputToFKey;
	static TMap<TTuple<uint8, EPixelStreamingInputAction>, FKey> GamepadInputToFKey;
};