// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Trace/ConcertTraceConfig.h"

#if UE_CONCERT_TRACE_ENABLED

namespace UE::ConcertTrace
{
	/** Checks whether an init event has been sent for the current trace session already. */
	bool HasSentInitEventToCurrentSession();

	/** @return Whether protocol tracing should generate data. */
	bool ShouldTraceConcertProtocols();

	/** Tracks that for the current tracing session, and init event was been sent. */
	void OnSendInitEvent();
}

#endif
