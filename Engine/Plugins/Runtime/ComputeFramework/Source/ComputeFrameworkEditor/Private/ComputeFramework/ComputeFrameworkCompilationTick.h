// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "TickableEditorObject.h"

/** Editor tickable object used to tick the shader compilation process. */
class FComputeFrameworkCompilationTick : public FTickableEditorObject
{
public:
	ETickableTickType GetTickableTickType() const override
	{
		return ETickableTickType::Always;
	}
	
	TStatId GetStatId() const override
	{
		RETURN_QUICK_DECLARE_CYCLE_STAT(FComputeFrameworkCompilationTick, STATGROUP_Tickables);
	}
	
	void Tick(float DeltaSeconds) override;
};
