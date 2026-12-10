// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "IO/Http/Client.h"
#include "IO/Http/LaneTrace.h"

#if !defined(NO_UE_INCLUDES)
#include <Containers/Array.h>
#include <HAL/CriticalSection.h>
#include <HAL/IConsoleManager.h>
#include <IO/IoBuffer.h>
#include <Math/UnrealMathUtility.h>
#include <Memory/MemoryView.h>
#include <Misc/ByteSwap.h>
#include <Misc/ScopeExit.h>
#include <Misc/ScopeLock.h>
#include <Misc/StringBuilder.h>
#include <ProfilingDebugging/CpuProfilerTrace.h>
#include <Tasks/Task.h>
#include <Trace/Trace.h>
#endif

#include <atomic>

#if defined(IAS_HTTP_FETCH) && IAS_HTTP_FETCH
// The platform implements the client over the browser's fetch(): no sockets (Engine/Platforms/<Platform>/.../CoreHttp)
#include "CoreHttp/FetchClient.inl"
#else
#include "Misc.inl"
#include "Socket.inl"
#include "Peer.inl"
#include "Socks.inl"
#include "ConnectionPool.inl"
#include "Activity.inl"
#include "Loop.inl"
#include "Api.inl"
#include "Test.inl"
#endif
