// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

/*=============================================================================
	MetalComputeShader.h: Metal RHI Compute Shader Class Definition.
=============================================================================*/

#pragma once

#include "MetalRHIPrivate.h"
#include "Shaders/Types/Templates/MetalBaseShader.h"


//------------------------------------------------------------------------------

#pragma mark - Metal RHI Compute Shader Class

class FMetalComputePipelineState : public FRHIComputePipelineState
{
public:
	FMetalComputePipelineState(FRHIComputeShader* InComputeShader, const FSpecializationContainerType& InSpecConstants)
		: FRHIComputePipelineState(InComputeShader)
		, SpecializationConstants(InSpecConstants)
	{
	}

	const FSpecializationContainerType& GetSpecializationConstants() const { return SpecializationConstants; }

private:
	FSpecializationContainerType SpecializationConstants;
};

class FMetalDevice;
class FMetalComputeShader : public TMetalBaseShader<FRHIComputeShader, SF_Compute>
{
public:
	FMetalComputeShader(FMetalDevice& Device, const FRHICreateShaderDesc& CreateShaderDesc, MTLLibraryPtr InLibrary);
	virtual ~FMetalComputeShader();

	// Release the Metal Pipeline.
	virtual void ReleaseMetalObjects() override;

	/** With bAllowFailure, a failed compile returns null instead of being fatal. */
	FMetalShaderPipelinePtr GetPipeline(const FSpecializationContainerType& SpecConstants = {}, bool bAllowFailure = false);

	// thread group counts
	int32 NumThreadsX;
	int32 NumThreadsY;
	int32 NumThreadsZ;

#if METAL_RHI_RAYTRACING
	/** Meta-data for function table binding indexes (UINT32_MAX if unavailable). */
	FMetalRayTracingHeader RayTracingBindings;
#endif // METAL_RHI_RAYTRACING

private:
	// Compute pipelines keyed by specialization constant hash (0 = no spec constants)
	TMap<uint32, FMetalShaderPipelinePtr> Pipelines;

	FCriticalSection PipelineCS;
};
