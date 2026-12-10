// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Engine/EngineCustomTimeStep.h"

#include "Misc/App.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(EngineCustomTimeStep)

void UEngineCustomTimeStep::UpdateApplicationLastTime()
{
	// Updates logical last time to match logical current time from last tick
	if (FMath::IsNearlyZero(FApp::GetLastTime()))
	{
		FApp::SetCurrentTime(FPlatformTime::Seconds() - 0.0001);
	}
	FApp::UpdateLastTime();
}

