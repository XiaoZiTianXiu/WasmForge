// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "RewindDebuggerUAFRuntime.h"

#if UAF_TRACE_ENABLED

namespace UE::UAF
{
	
void FRewindDebuggerUAFRuntime::RecordingStarted()
{
	UE::Trace::ToggleChannel(TEXT("UAF"), true);
}

void FRewindDebuggerUAFRuntime::RecordingStopped()
{
	UE::Trace::ToggleChannel(TEXT("UAF"), false);
}

void FRewindDebuggerUAFRuntime::Clear()
{
	FUAFTrace::Reset();
}

}

#endif
	
