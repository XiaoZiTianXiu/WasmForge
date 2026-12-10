// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "Math/Color.h"
#include "Logging/LogVerbosity.h"
#include "UObject/NameTypes.h"

struct FLogEntryItem
{
	FString Category;
	FLinearColor CategoryColor = FLinearColor::White;
	ELogVerbosity::Type Verbosity = ELogVerbosity::Log;
	FString Line;
	int64 UserData = 0;
	FName TagName = NAME_None;
};
