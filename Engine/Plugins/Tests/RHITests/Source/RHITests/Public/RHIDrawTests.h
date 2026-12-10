// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "RHITestsCommon.h"

class FRHIDrawTests
{
public:

	static bool Test_DrawBaseVertexAndInstanceDirect(FRHICommandListImmediate& RHICmdList);
	static bool Test_DrawBaseVertexAndInstanceIndirect(FRHICommandListImmediate& RHICmdList);
	static bool Test_MultiDrawIndirect(FRHICommandListImmediate& RHICmdList);

private:

	enum class EDrawKind
	{
		Direct,
		Indirect,
	};

	static bool InternalDrawBaseVertexAndInstance(FRHICommandListImmediate& RHICmdList, EDrawKind DrawKind, const TCHAR* TestName);
};

