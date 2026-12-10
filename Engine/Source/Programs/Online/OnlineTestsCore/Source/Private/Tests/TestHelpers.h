// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Logging/LogCategory.h"
#include "Logging/LogVerbosity.h"

class FScopeDisableWarningsInLog
{
public:
	FScopeDisableWarningsInLog(FLogCategoryBase* InLogPtr);
	~FScopeDisableWarningsInLog();

private:
	FLogCategoryBase* LogPtr;
	ELogVerbosity::Type OldLogLevel;
};