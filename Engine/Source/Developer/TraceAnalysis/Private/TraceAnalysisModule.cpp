// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "TraceAnalysisModule.h"

#include "Modules/ModuleManager.h"

////////////////////////////////////////////////////////////////////////////////
void FTraceAnalysisModule::StartupModule()
{
}

////////////////////////////////////////////////////////////////////////////////
FName FTraceAnalysisModule::GetMessageLogName()
{
	static FName Name("TraceAnalysis");
	return Name;
}

////////////////////////////////////////////////////////////////////////////////
IMPLEMENT_MODULE(FTraceAnalysisModule, TraceAnalysis);
