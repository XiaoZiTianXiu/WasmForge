// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "RHITestsCommon.h"

class FRHIShaderBundleTests
{
public:
	static bool Test_ComputeShaderBundle(FRHICommandListImmediate& RHICmdList);
	static bool Test_GraphicsShaderBundle_MSPS(FRHICommandListImmediate& RHICmdList);
	static bool Test_GraphicsShaderBundle_VSPS(FRHICommandListImmediate& RHICmdList);
};
