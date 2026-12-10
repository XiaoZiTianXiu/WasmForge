// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "LaunchEngineLoop.h"
#include "Misc/DirectHeaderCompiling.h"

#if !UE_DIRECT_HEADER_COMPILING(RequiredProgramMainCPPInclude)
// this is highly sketchy, but we need some stuff from launchengineloop.cpp
#include "Runtime/Launch/Private/LaunchEngineLoop.cpp"
#endif
