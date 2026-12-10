// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "UbaStringBuffer.h"

namespace uba
{
	class Event;
	class LogWriter;
	class NetworkBackend;

	// Connects to a cache server and hosts a http server showing live cache server status.
	// Runs until exitEvent is set.
	bool RunCacheProxy(LogWriter& logWriter, NetworkBackend& backend, Event& exitEvent, StringView cacheHost, u16 cachePort, u16 httpPort, const u8* cryptoKey128);
}
