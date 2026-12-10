// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "HAL/Platform.h"
#include "Containers/Map.h"
#include "PixelStreamingInputMessage.h"
#include "PixelStreamingInputProtocolMap.h"
#include "Dom/JsonObject.h"

class FInputProtocolMap;

struct PIXELSTREAMINGINPUT_API FPixelStreamingInputProtocol
{
public:
	static FInputProtocolMap ToStreamerProtocol;
	static FInputProtocolMap FromStreamerProtocol;

	static TSharedPtr<FJsonObject> ToJson(EPixelStreamingMessageDirection Direction);
};