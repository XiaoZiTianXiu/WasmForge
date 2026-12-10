// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

// Export symbol data from Apple's .dSYM format to something that can be parsed on non-Apple platforms
int32 RunDsymExporter(int32 ArgC, TCHAR* Argv[]);


