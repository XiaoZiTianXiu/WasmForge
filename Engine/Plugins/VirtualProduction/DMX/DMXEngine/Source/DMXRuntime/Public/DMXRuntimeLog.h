// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

DECLARE_LOG_CATEGORY_CLASS(LogDMXRuntime, Log, All);

#define UE_LOG_DMXRUNTIME(Verbosity, Format, ...) \
{ \
	UE_LOG(LogDMXRuntime, Verbosity, Format, ##__VA_ARGS__); \
}

#define UE_CLOG_DMXRUNTIME(Conditional, Verbosity, Format, ...) \
{ \
	UE_CLOG(Conditional, LogDMXRuntime, Verbosity, Format, ##__VA_ARGS__); \
}
