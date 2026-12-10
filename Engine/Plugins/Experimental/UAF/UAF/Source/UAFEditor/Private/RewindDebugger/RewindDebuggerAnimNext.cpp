// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "RewindDebuggerAnimNext.h"

#if UAF_TRACE_ENABLED
#include "IGameplayProvider.h"

FRewindDebuggerUAF::FRewindDebuggerUAF()
{

}

void FRewindDebuggerUAF::Update(float DeltaTime, IRewindDebugger* RewindDebugger)
{
	// Future place to sync anim next workspace editor debugging when scrubbing
}

#endif // UAF_TRACE_ENABLED
