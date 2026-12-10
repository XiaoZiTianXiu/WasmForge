// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "RHITestsCommon.h"

class FRHIReservedResourceTests
{
public:

	static bool Test_ReservedResource_CreateTexture(FRHICommandListImmediate& RHICmdList);
	static bool Test_ReservedResource_CreateTextureWithMips(FRHICommandListImmediate& RHICmdList);
	static bool Test_ReservedResource_CreateVolumeTexture(FRHICommandListImmediate& RHICmdList);
	static bool Test_ReservedResource_CreateBuffer(FRHICommandListImmediate& RHICmdList);
	static bool Test_ReservedResource_CommitBuffer(FRHICommandListImmediate& RHICmdList);
	static bool Test_ReservedResource_DecommitBuffer(FRHICommandListImmediate& RHICmdList);
};

