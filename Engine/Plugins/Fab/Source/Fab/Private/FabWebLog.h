// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Logging/LogVerbosity.h"

namespace FabWebLog
{
	/**
	 * Log a message the Fab web frontend reported through window.ue.fab.log*. Game thread only.
	 *
	 * Payload is the frontend's captureError() JSON — { message, stack, url, context } — or any plain
	 * string; anything that isn't that shape is logged as-is. Output is sanitized and capped at 8 KB.
	 *
	 * Identical consecutive payloads inside a short window collapse into a count reported on the next
	 * line for that payload. If a burst is the last thing logged, its trailing count is dropped.
	 */
	void Log(ELogVerbosity::Type Verbosity, const FString& Payload);
}
