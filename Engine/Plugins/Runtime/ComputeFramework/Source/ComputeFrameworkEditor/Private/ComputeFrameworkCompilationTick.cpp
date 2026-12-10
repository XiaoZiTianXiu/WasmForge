// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ComputeFramework/ComputeFrameworkCompilationTick.h"

#include "ComputeFramework/ComputeFramework.h"

void FComputeFrameworkCompilationTick::Tick(float DeltaSeconds)
{
	ComputeFramework::TickCompilation(DeltaSeconds);
}
