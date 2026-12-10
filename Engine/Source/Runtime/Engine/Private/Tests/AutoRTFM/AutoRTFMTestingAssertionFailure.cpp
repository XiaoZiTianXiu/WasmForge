// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AutoRTFM/Testing.h"
#include "Misc/AssertionMacros.h"

#if WITH_DEV_AUTOMATION_TESTS

void AutoRTFM::Testing::AssertionFailure(const char* Expression, const char* File, int Line)
{
	FDebug::AssertFailed(Expression, File, Line);
}

#endif
