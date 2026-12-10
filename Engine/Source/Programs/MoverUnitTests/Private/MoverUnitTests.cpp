// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "HAL/PlatformMisc.h"
#include "Logging/LogScopedVerbosityOverride.h"
#include "Misc/CommandLine.h"
#include "Misc/PackageName.h"
#include "Modules/ModuleManager.h"
#include "MoverUnitTests.h"
#include "MoverTestPhysicsWorld.h"
#include "Serialization/AsyncLoading2.h"
#include "SlateGlobals.h"
#include "Styling/SlateWidgetStyleContainerBase.h"
#include "TestCommon/Initialization.h"

#include <catch2/catch_test_macros.hpp>

DEFINE_LOG_CATEGORY(LogMoverUnitTests);

GROUP_BEFORE_GLOBAL(Catch::DefaultGroup)
{
	// Add command-line options always needed for the tests
	FCommandLine::Append(TEXT(" -nullrhi -unattended"));

	{
		// Find the engine directory before InitAll() enables the platform file stub. Prevents warnings.
		FPlatformMisc::EngineDir();

		// Silence some warnings during initialization unrelated to the tests
		LOG_SCOPE_VERBOSITY_OVERRIDE(LogSlate, ELogVerbosity::Error);
		LOG_SCOPE_VERBOSITY_OVERRIDE(LogSlateStyle, ELogVerbosity::Error);
		LOG_SCOPE_VERBOSITY_OVERRIDE(LogUObjectGlobals, ELogVerbosity::Fatal);
		LOG_SCOPE_VERBOSITY_OVERRIDE(LogStreaming, ELogVerbosity::Error);
		// InitAll constructs every CDO, including the subsystem of Mover's Water dependency, which loads plugin meshes
		// that the stubbed platform file can't resolve.
		LOG_SCOPE_VERBOSITY_OVERRIDE(LogPackageName, ELogVerbosity::Fatal);
		InitAll(true, true);
	}

	FModuleManager::Get().LoadModule(TEXT("Mover"));
}

GROUP_AFTER_GLOBAL(Catch::DefaultGroup)
{
	// TermGamePhys uses CoreUObject delegates and must run before CleanupAll tears down CoreUObject.
	UE::Mover::Test::ShutdownGamePhys();
	CleanupAll();
}
