// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

class FRHICommandListImmediate;

namespace RHIBindlessTests
{
	bool Test_ResourceCollection(FRHICommandListImmediate& RHICmdList);
	bool Test_DescriptorRange_SRV(FRHICommandListImmediate& RHICmdList);
	bool Test_DescriptorRange_UpdateWithOffset(FRHICommandListImmediate& RHICmdList);
	bool Test_DescriptorRange_UAV(FRHICommandListImmediate& RHICmdList);
	bool Test_DescriptorRange_SRV_And_UAV(FRHICommandListImmediate& RHICmdList);
	bool Test_DescriptorRange_MixedResourceTypes(FRHICommandListImmediate& RHICmdList);
	bool Test_BindlessAccessibleUniformBuffer(FRHICommandListImmediate& RHICmdList);
}
