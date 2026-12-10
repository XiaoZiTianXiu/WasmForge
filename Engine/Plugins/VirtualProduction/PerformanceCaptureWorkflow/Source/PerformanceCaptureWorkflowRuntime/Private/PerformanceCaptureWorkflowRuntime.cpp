// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#include "PerformanceCaptureWorkflowRuntime.h"

#define LOCTEXT_NAMESPACE "FPerformanceCaptureWorkflowRuntimeModule"

DEFINE_LOG_CATEGORY(LogPCapRuntime);

void FPerformanceCaptureWorkflowRuntimeModule::StartupModule()
{
	
}

void FPerformanceCaptureWorkflowRuntimeModule::ShutdownModule()
{
    
}

#undef LOCTEXT_NAMESPACE
    
IMPLEMENT_MODULE(FPerformanceCaptureWorkflowRuntimeModule, PerformanceCaptureWorkflowRuntime)