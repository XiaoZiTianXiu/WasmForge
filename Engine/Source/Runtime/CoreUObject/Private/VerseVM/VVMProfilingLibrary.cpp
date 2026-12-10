// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

// Must include its own header first
#include "VerseVM/VVMProfilingLibrary.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(VVMProfilingLibrary)

FVerseBeginProfilingEventHandler FVerseProfilingDelegates::OnBeginProfilingEvent;
FVerseEndProfilingEventHandler FVerseProfilingDelegates::OnEndProfilingEvent;

void FVerseProfilingDelegates::RaiseBeginProfilingEvent()
{
	OnBeginProfilingEvent.Broadcast();
}

void FVerseProfilingDelegates::RaiseEndProfilingEvent(const char* UserTag, double TimeInMs, const FProfileLocus& Locus)
{
	OnEndProfilingEvent.Broadcast(UserTag, TimeInMs, Locus);
}
