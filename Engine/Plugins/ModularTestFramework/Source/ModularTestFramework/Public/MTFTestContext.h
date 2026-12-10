// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Misc/AutomationTest.h"

#include "MTFTestContext.generated.h"

/** Runtime contexts a test requires / a suite supports. Bitflags so a test can declare
 *  combinations (e.g. Client | Server for any game process; Editor only for editor-world
 *  tests). Mirrors FAutomation's EAutomationTestFlags context bits. UENUM at global
 *  scope so BP/Verse/Python authors can subclass UModularTest/UModularTestSuite and
 *  override GetRequiredContext / GetSupportedContexts directly. */
UENUM(BlueprintType, Flags, meta = (Bitflags))
enum class EMTFTestContext : uint8
{
	None       = 0,
	Editor     = 1 << 0,
	Client     = 1 << 1,
	Server     = 1 << 2,
	Commandlet = 1 << 3,
};
ENUM_CLASS_FLAGS(EMTFTestContext)

namespace UE::MTF
{
	/** Probes process state to determine which contexts the current process supports.
	 *  Mirrors FAutomation's predicates in AutomationTest.cpp. Listen-server
	 *  returns Client | Server. Plain -game (no -server) returns Client. -server returns
	 *  Server. Editor returns Editor. Commandlet runner returns Commandlet. */
	MODULARTESTFRAMEWORK_API EMTFTestContext GetCurrentProcessContexts();

	/** All currently-defined context bits OR'd together. Convenience for suites that
	 *  declare "I support running in any context" (the framework intersects with
	 *  GetCurrentProcessContexts at dispatch). */
	inline constexpr EMTFTestContext All =
		EMTFTestContext::Editor
		| EMTFTestContext::Client
		| EMTFTestContext::Server
		| EMTFTestContext::Commandlet;

	/** Test runs if Suite has bits to provide AND (test is wildcard OR overlaps with Supported).
	 *  `Supported == None` means no context is deliverable in this dispatch -- overrides the
	 *  test's wildcard. The caller is expected to pass already-effective contexts (i.e.
	 *  Suite.GetSupportedContexts() & UE::MTF::GetCurrentProcessContexts()) so this function
	 *  doesn't need to know about process state. */
	inline bool Matches(EMTFTestContext Required, EMTFTestContext Supported)
	{
		if (Supported == EMTFTestContext::None)
		{
			return false;
		}
		return Required == EMTFTestContext::None || EnumHasAnyFlags(Required, Supported);
	}

	/** The executor's per-test applicability decision as one named function so every surface (executor
	 *  dispatch, runner-UI count, row greying) shares it verbatim instead of re-deriving the intersect. */
	MODULARTESTFRAMEWORK_API bool IsTestApplicable(EMTFTestContext RequiredContext, EMTFTestContext SuiteSupportedContexts, EMTFTestContext ProcessContexts);

	/** Identity mapping: MTF's bit values match FAutomation's context bits one-for-one
	 *  (Editor=1, Client=2, Server=4, Commandlet=8). */
	MODULARTESTFRAMEWORK_API EAutomationTestFlags ToFAutomationFlags(EMTFTestContext Context);

	/** Convenience: MTF context translated to full FAutomation flags including the filter
	 *  / priority tail used uniformly by MTF's reporting surfaces. Single source of truth. */
	MODULARTESTFRAMEWORK_API EAutomationTestFlags MakeFullFlags(EMTFTestContext Context);

	/** Pipe-joined human-readable names: "Client|Server", "Editor", "None", etc. */
	MODULARTESTFRAMEWORK_API FString ToString(EMTFTestContext Context);
}
