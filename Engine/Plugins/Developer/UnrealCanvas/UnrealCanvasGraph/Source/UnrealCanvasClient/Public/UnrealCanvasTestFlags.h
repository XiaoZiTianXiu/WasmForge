// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#if WITH_DEV_AUTOMATION_TESTS

#include "Misc/AutomationTest.h"

/**
 * Flags shared by every Unreal Canvas automation test, in every module of this plugin.
 *
 * Shared rather than repeated per file: unity builds fold a module's test .cpp files into one
 * translation unit, so a per-file copy is a redefinition error the moment a second test file exists
 * -- and the alternative of giving each file its own differently-named constant would let the flags
 * themselves drift, which is how a test quietly stops running in the filter someone is watching.
 * That argument does not stop at the module boundary, which is why this sits in Public: the whole
 * plugin's tests run under one `Unreal Canvas` filter, and a second module inventing its own flags would
 * split that filter in two without anybody noticing. Nothing is shipped by it -- the file is empty
 * outside WITH_DEV_AUTOMATION_TESTS.
 *
 * EditorContext because these exercise editor-side code; EngineFilter to put them in the same
 * bucket as the engine's own tests rather than a product-specific filter nobody runs.
 */
namespace UnrealCanvasTest
{
	static constexpr EAutomationTestFlags Flags =
		EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter;
}

#endif // WITH_DEV_AUTOMATION_TESTS
