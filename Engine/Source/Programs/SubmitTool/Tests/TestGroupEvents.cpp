// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#if WITH_LOW_LEVEL_TESTS

#include "TestCommon/Initialization.h"

#include "Logging/LogScopedVerbosityOverride.h"
#include "Logging/SubmitToolLog.h"

#include <catch2/catch_test_macros.hpp>

GROUP_BEFORE_GLOBAL(Catch::DefaultGroup)
{
	InitAll(true, true);

	// silence most logging in test mode except fatal errors
	LogSubmitToolP4Debug.SetVerbosity(ELogVerbosity::Fatal);
	LogSubmitToolDebug.SetVerbosity(ELogVerbosity::Fatal);
	LogSubmitTool.SetVerbosity(ELogVerbosity::Fatal);
}

GROUP_AFTER_GLOBAL(Catch::DefaultGroup)
{
	CleanupAll();
}

#endif