// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#if WITH_CHAOS_VISUAL_DEBUGGER

#if UE_ENABLE_INCLUDE_ORDER_DEPRECATED_IN_5_8
#include <atomic>
#include "Containers/Array.h"
#include "Containers/SpscQueue.h"
#include "Delegates/Delegate.h"
#include "Serialization/BitWriter.h"
#include "Templates/UniquePtr.h"
#endif // UE_ENABLE_INCLUDE_ORDER_DEPRECATED_IN_5_8

#include "RelayTraceDataWriter.h"

namespace Chaos::VD
{
class UE_DEPRECATED(5.8, "Use UE::TraceBasedDebuggers::FRelayTraceDataWriter directly instead.") FRelayTraceWriter : public UE::TraceBasedDebuggers::FRelayTraceDataWriter
{
public:
	FRelayTraceWriter();
	~FRelayTraceWriter();
};

}
#endif // WITH_CHAOS_VISUAL_DEBUGGER
