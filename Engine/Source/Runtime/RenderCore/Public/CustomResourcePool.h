// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once
#include "CoreMinimal.h"

class FRHICommandListImmediate;

class ICustomResourcePool
{
public:
	virtual ~ICustomResourcePool() = default;
	virtual void Tick(FRHICommandListImmediate& RHICmdList) = 0;

	static RENDERCORE_API void TickPoolElements(FRHICommandListImmediate& RHICmdList);
};
extern RENDERCORE_API ICustomResourcePool* GCustomResourcePool;
