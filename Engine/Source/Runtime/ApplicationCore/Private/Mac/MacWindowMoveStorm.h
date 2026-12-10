// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreTypes.h"

#if !UE_BUILD_SHIPPING

/**
 * Diagnostics for the window move re-entrancy guard, shared by the
 * Mac.SimulateWindowScreenChangeStorm console command and the automation test that asserts on it.
 *
 * Everything here is game thread only, and only meaningful on Mac.
 */
namespace UE::Mac::WindowMoveDiagnostics
{
	/** Called on entry to the window move handler. Tracks nesting depth and the high-water mark. */
	void EnterHandler();

	/** Called on exit from the window move handler. */
	void LeaveHandler();

	/** Handler calls currently on the stack. 1 means nothing is nesting. */
	int32 GetCurrentDepth();

	/** Highest depth seen since the last ResetMaxDepth. */
	int32 GetMaxDepth();

	void ResetMaxDepth();

	/**
	 * Posts NumNotifications interleaved screen-change notifications through the real window move
	 * handler, then waits for them to drain.
	 *
	 * Each notification is posted while the previous one is still on the stack, because
	 * CFRunLoopSource signals are one-shot: a batch queued up front coalesces into a single signal and
	 * never nests, which is not the situation the crash arises from.
	 *
	 * Requires the game thread and at least one open window; the wait relies on a main thread that
	 * services its run loop, which an open window implies.
	 *
	 * @return highest handler depth reached, or INDEX_NONE if prerequisites are missing or the drain did not complete.
	 */
	int32 RunStorm(int32 NumNotifications);
}

#endif // !UE_BUILD_SHIPPING
