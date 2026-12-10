// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

class FRHICommandListImmediate;

class FRHIClearTextureTests
{
public:
	static bool Test_ClearTexture(FRHICommandListImmediate& RHICmdList);
};
