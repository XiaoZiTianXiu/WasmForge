// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Misc/EnumClassFlags.h"

/**
 * Which of FLoreResult's text channels a call is asked to accumulate.
 *
 * Nothing is accumulated unless asked for: every entry costs an FString, and Trace and Debug are
 * the high-volume levels.
 */
enum class ELoreFoldChannels : uint8
{
	None     = 0,
	Trace    = 1 << 0,
	Debug    = 1 << 1,
	Messages = 1 << 2,
	Warnings = 1 << 3,
	Errors   = 1 << 4,

	All      = Trace | Debug | Messages | Warnings | Errors,
};
ENUM_CLASS_FLAGS(ELoreFoldChannels);

class FLoreResult
{
public:
	LORECORE_API bool IsSuccess() const;

	int32 StatusCode = MAX_int32;

	/** Wall-clock seconds the native call blocked for. Set by the driver, never by folding. */
	double DurationSeconds = 0.0;

	/**
	 * Whether the LORE_EVENT_END that terminates the callback stream arrived.
	 *
	 * lore.h documents END as always emitted, after COMPLETE. Its absence means the stream was
	 * truncated, so the status COMPLETE reported describes an operation that may not have finished
	 * -- which is why IsSuccess() requires both.
	 */
	bool bEndEventDelivered = false;

	TArray<FString> Trace;
	TArray<FString> Debug;
	TArray<FString> Messages;
	TArray<FString> Warnings;
	TArray<FString> Errors;
};