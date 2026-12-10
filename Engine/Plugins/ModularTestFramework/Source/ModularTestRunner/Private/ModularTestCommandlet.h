// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Commandlets/Commandlet.h"
#include "ModularTestCommandlet.generated.h"

/**
 * Commandlet runner for the Modular Test Framework.
 *
 * Most tests run in a game or editor host via the command-line arg path:
 *   UnrealEditor-Cmd.exe <Project>.uproject -game -ModularTest.Run=<Plugin> [options]
 *
 * This commandlet exists for the narrow case where tests need IsRunningCommandlet() == true
 * (e.g. verifying Editor-type modules handle commandlet startup safely, or testing code paths
 * that behave differently when Slate/LevelEditor are not initialized).
 *
 * Usage:
 *   UnrealEditor-Cmd.exe <Project>.uproject -run=ModularTest -ModularTest.Run=<Plugin> -Unattended -stdout -log
 */
UCLASS()
class UModularTestCommandlet : public UCommandlet
{
	GENERATED_BODY()
public:
	UModularTestCommandlet();
	AUTORTFM_DISABLE virtual int32 Main(const FString& Params) override;
};
