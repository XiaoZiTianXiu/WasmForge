// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "NDIMediaModule.h"
#include "Templates/SharedPointer.h"

namespace UE::NDIMedia::Tests
{
	/**
	 * Returns the loaded NDI runtime library, or null if it is not loaded, in which case the test should skip.
	 *
	 * On Linux the runtime needs system libraries that may be absent, so a missing runtime is only noted. Elsewhere the
	 * runtime ships with the plugin, so a missing one is reported as a warning, which does not fail the test.
	 */
	inline TSharedPtr<FNDIMediaRuntimeLibrary> GetLoadedRuntimeOrSkip(FAutomationTestBase& InTest)
	{
		TSharedPtr<FNDIMediaRuntimeLibrary> Library = FNDIMediaModule::GetNDIRuntimeLibrary();
		if (Library && Library->IsLoaded())
		{
			return Library;
		}

#if PLATFORM_LINUX
		InTest.AddInfo(TEXT("Skipped: the NDI runtime library is not loaded."));
#else
		InTest.AddWarning(TEXT("Skipped: the NDI runtime library ships with the plugin on this platform but is not loaded."));
#endif
		return nullptr;
	}
}

#endif // WITH_DEV_AUTOMATION_TESTS
