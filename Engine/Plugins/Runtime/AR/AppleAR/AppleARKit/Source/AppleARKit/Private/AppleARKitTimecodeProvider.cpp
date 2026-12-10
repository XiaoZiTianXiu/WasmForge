// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AppleARKitTimecodeProvider.h"
#include "HAL/PlatformTime.h"


UAppleARKitTimecodeProvider::UAppleARKitTimecodeProvider()
	: FrameRate(60, 1)
{
}

bool UAppleARKitTimecodeProvider::Initialize(class UEngine*)
{
	return true;
}

void UAppleARKitTimecodeProvider::Shutdown(class UEngine*)
{
}

FQualifiedFrameTime UAppleARKitTimecodeProvider::GetQualifiedFrameTime() const
{
	// We construct a timecode to not have subframe.
	FTimecode Timecode = FTimecode(FPlatformTime::Seconds(), FrameRate, true);
	return FQualifiedFrameTime(Timecode, FrameRate);
}

ETimecodeProviderSynchronizationState UAppleARKitTimecodeProvider::GetSynchronizationState() const
{
	return ETimecodeProviderSynchronizationState::Synchronized;
}

