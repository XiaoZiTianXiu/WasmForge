// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "BackgroundHttpResponseImpl.h"
#include "Interfaces/IBackgroundHttpRequest.h"

/**
 * Contains implementation of some common functions that don't vary between implementation
 */
class FAndroidPlatformBackgroundHttpResponse
	: public FBackgroundHttpResponseImpl
{
public:
    //Provide constructor to create an already
    FAndroidPlatformBackgroundHttpResponse(int32 ResponseCode, const FString& TempContentFilePath);
};
