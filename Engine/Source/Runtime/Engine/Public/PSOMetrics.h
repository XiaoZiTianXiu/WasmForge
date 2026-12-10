// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

/*=============================================================================
	PSOMetrics.h
=============================================================================*/

#pragma once

#include "Delegates/Delegate.h"

/**
 * Accumulate PSO metric is called for each individual PSO compilation.
 * At the moment only IOS and Android platforms will call this.
 */ 
extern ENGINE_API void AccumulatePSOMetrics(float CompilationDuration);

// retrieves the current metrics and set it to zero
extern ENGINE_API void GetPSOCompilationMetrics(float& DurationSum, int& Count);
