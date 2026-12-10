// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "PixelStreamingInputConversion.h"

TMap<TTuple<EPixelStreamingXRSystem, EControllerHand, uint8, EPixelStreamingInputAction>, FKey> FPixelStreamingInputConverter::XRInputToFKey;
TMap<TTuple<uint8, EPixelStreamingInputAction>, FKey> FPixelStreamingInputConverter::GamepadInputToFKey;
