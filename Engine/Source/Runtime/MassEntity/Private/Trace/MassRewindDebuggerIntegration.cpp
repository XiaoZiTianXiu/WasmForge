// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MassRewindDebuggerIntegration.h"
#include "Trace/Trace.h"

void FMassRewindDebuggerRuntimeExtension::RecordingStarted()
{
	UE::Trace::ToggleChannel(TEXT("MassChannel"), true);
}

void FMassRewindDebuggerRuntimeExtension::RecordingStopped()
{
	UE::Trace::ToggleChannel(TEXT("MassChannel"), false);
}
