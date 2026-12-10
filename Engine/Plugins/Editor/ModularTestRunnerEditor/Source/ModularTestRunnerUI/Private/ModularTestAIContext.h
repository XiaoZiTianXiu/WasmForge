// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

#if WITH_MODULAR_TEST_RUNNER

class FPluginItem;
class FSuiteItem;

namespace ModularTestAIContext
{
	// Exported: ModularTestRunnerUITests's automation tests call these directly, bypassing the module boundary.
	MODULARTESTRUNNERUI_API FString BuildContextForNewSuite(const FPluginItem& Plugin);
	MODULARTESTRUNNERUI_API FString BuildContextForNewTest(const FSuiteItem& Suite);
}

#endif // WITH_MODULAR_TEST_RUNNER
