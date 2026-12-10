// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Templates/SharedPointer.h"

class FTmvMediaFrameMipBuffer;

/**
* A shared mip buffer acquired from a pool that handles returning to the pool upon release.
*/
typedef TSharedPtr<FTmvMediaFrameMipBuffer, ESPMode::ThreadSafe> FTmvMediaFrameMipBufferHandle;
