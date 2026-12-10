// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "CustomResourcePool.h"
#include "CoreGlobals.h"

ICustomResourcePool* GCustomResourcePool = nullptr;

void ICustomResourcePool::TickPoolElements(FRHICommandListImmediate& RHICmdList)
{
	check(IsInRenderingThread());
	if (GCustomResourcePool)
	{
		GCustomResourcePool->Tick(RHICmdList);
	}
}
