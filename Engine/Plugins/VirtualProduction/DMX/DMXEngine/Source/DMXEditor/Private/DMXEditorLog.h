// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

DECLARE_LOG_CATEGORY_CLASS(LogDMXEditor, Log, All);

#define UE_LOG_DMXEDITOR(Verbosity, Format, ...) \
{ \
	UE_LOG(LogDMXEditor, Verbosity, Format, ##__VA_ARGS__); \
}

#define UE_CLOG_DMXEDITOR(Conditional, Verbosity, Format, ...) \
{ \
	UE_CLOG(Conditional, LogDMXEditor, Verbosity, Format, ##__VA_ARGS__); \
}