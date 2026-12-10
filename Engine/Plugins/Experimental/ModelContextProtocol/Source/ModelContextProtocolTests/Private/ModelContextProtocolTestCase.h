// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Misc/AutomationTest.h"
#include "Misc/ScopeExit.h"
#include "Templates/Function.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace UE::ModelContextProtocol::Tests
{
	inline void RunTestCase(FAutomationTestBase& Test, const FString& Name, TFunctionRef<void()> Run)
	{
		Test.PushContext(Name);
		ON_SCOPE_EXIT { Test.PopContext(); };
		Run();
	}
}

#endif
