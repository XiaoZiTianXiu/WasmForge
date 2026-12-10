// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "RHITestsCommon.h"

/**
 * Set of tests for binding UAVs to non-compute shaders
 */

class FRHIGraphicsUAVTests
{
public:

	static bool Test_GraphicsUAV_PixelShader(FRHICommandListImmediate& RHICmdList);
	static bool Test_GraphicsUAV_VertexShader(FRHICommandListImmediate& RHICmdList);
};

