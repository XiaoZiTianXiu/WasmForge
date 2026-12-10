// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "HAL/Platform.h"
#include "RequiredProgramMainCPPInclude.h"

#if IS_PROGRAM
IMPLEMENT_APPLICATION(LiveLinkHubLauncher, "LiveLinkHub");
#else
FEngineLoop GEngineLoop;
#endif
