// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

/*=============================================================================
	GPUDebugCrashUtils.h: Utilities for crashing the GPU in various ways on purpose.
	=============================================================================*/
#include "RenderGraphBuilder.h"

extern RENDERCORE_API void ScheduleGPUDebugCrash(FRDGBuilder& GraphBuilder);
