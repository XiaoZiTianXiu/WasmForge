// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "HAL/Platform.h"

#define UE_API LIVELINK_API

class ILiveLinkClient;

/** References the live link client */
struct FLiveLinkClientReference
{
public:
	UE_API ILiveLinkClient* GetClient() const;
};

#undef UE_API
