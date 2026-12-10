// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once
#include "CoreMinimal.h"

struct FNavLogRecord;

namespace NavLogLine
{
	// One concise, single-line summary of a record for the UE_LOGF (Verbose) durable stream.
	// Never includes the callstack (that would flood the log file).
	FString FormatLogLine(const FNavLogRecord& R);
}
