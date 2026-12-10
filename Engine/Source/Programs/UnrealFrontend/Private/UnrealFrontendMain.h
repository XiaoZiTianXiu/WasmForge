// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

DECLARE_LOG_CATEGORY_EXTERN(LogUFECommands, All, All);

/**
 * The application's main function.
 *
 * @param CommandLine The application command line.
 * @return Application's exit value.
 */
int32 UnrealFrontendMain( const TCHAR* CommandLine );
