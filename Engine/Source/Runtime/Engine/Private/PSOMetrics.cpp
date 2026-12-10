// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

/*=============================================================================
	PSOMetrics.cpp: 
=============================================================================*/

#include "PSOMetrics.h"
#include "HAL/CriticalSection.h"

namespace PSOMetrics
{
	FCriticalSection PSOCriticalSection;
	float DurationSum = 0;
	int Count = 0;
}

void AccumulatePSOMetrics(float CompilationDuration)
{
	FScopeLock ScopeLock(&PSOMetrics::PSOCriticalSection);
	
	PSOMetrics::DurationSum += CompilationDuration;
	++PSOMetrics::Count;
}

void GetPSOCompilationMetrics(float& DurationSum, int& Count)
{
	// we need this scope because this will be called from the GameThread
	FScopeLock ScopeLock(&PSOMetrics::PSOCriticalSection);

	DurationSum = PSOMetrics::DurationSum;
	Count = PSOMetrics::Count;

	DurationSum = 0;
	Count = 0;
}
