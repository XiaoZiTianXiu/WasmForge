// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ProfilingDebugging/ModuleDiagnostics.h"

#include "Trace/Detail/Channel.h"

////////////////////////////////////////////////////////////////////////////////
UE_TRACE_CHANNEL_DEFINE(ModuleChannel, "Module information needed for symbols resolution", true)
 
UE_TRACE_EVENT_DEFINE(Diagnostics, ModuleInit)
UE_TRACE_EVENT_DEFINE(Diagnostics, ModuleLoad)
UE_TRACE_EVENT_DEFINE(Diagnostics, ModuleUnload)
