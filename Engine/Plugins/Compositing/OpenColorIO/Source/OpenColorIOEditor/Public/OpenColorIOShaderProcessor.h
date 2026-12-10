// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "TickableEditorObject.h"

#include "OpenColorIOShaderCompilationManager.h"


// Handles ticking the shader compilation manager and dispatch the results
//
class FOpenColorIOShaderProcessorTickable : FTickableEditorObject
{
	virtual ETickableTickType GetTickableTickType() const override
	{
		return ETickableTickType::Always;
	}

	virtual void Tick(float DeltaSeconds) override
	{
		GOpenColorIOShaderCompilationManager.Tick(DeltaSeconds);
		GOpenColorIOShaderCompilationManager.ProcessAsyncResults();
	}

	virtual TStatId GetStatId() const
	{
		RETURN_QUICK_DECLARE_CYCLE_STAT(FOpenColorIOShaderProcessorTickable, STATGROUP_Tickables);
	}
};