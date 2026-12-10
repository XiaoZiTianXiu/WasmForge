// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreTypes.h"

#if HAS_EVENTLOOP_NOTIFIER_EVENTFD
#include "EventLoop/BSDSocket/EventLoopNotifierEventFd.h"
namespace UE::EventLoop
{
using FEventLoopNotifier = FEventLoopNotifierEventFd;
}
#elif PLATFORM_HAS_BSD_SOCKETS && !PLATFORM_HAS_BSD_SOCKET_FEATURE_WINSOCKETS
#include "EventLoop/BSDSocket/EventLoopNotifierSocket.h"
namespace UE::EventLoop
{
using FEventLoopNotifier = FEventLoopNotifierSocket;
}
#endif
