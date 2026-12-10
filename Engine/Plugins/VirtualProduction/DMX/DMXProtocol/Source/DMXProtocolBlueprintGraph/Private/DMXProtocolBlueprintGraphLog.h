// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

DECLARE_LOG_CATEGORY_EXTERN(LogDMXProtocolBlueprintGraph, Log, All);

#define UE_LOG_DMXPROTOCOLBLUEPRINTGRAPH(Verbosity, Format, ...) \
{ \
	UE_LOG(LogDMXProtocolBlueprintGraph, Verbosity, Format, ##__VA_ARGS__); \
}

#define UE_CLOG_DMXPROTOCOLBLUEPRINTGRAPH(Conditional, Verbosity, Format, ...) \
{ \
	UE_CLOG(Conditional, LogDMXProtocolBlueprintGraph, Verbosity, Format, ##__VA_ARGS__); \
}
