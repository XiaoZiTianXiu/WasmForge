// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreTypes.h"
#include "LowLevelNetTraceModule.h"

#if UE_LOW_LEVEL_NET_TRACE_ENABLED

class ILowLevelNetTrace
{
public:
	virtual ~ILowLevelNetTrace() = default;

	virtual bool UpdateSnapshot( FLowLevelNetTraceSnapshot& OutSnapshot ) = 0;
};

#endif // UE_LOW_LEVEL_NET_TRACE_ENABLED