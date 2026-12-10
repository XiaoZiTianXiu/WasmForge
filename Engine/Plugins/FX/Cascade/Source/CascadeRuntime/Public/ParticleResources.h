// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

/*=============================================================================
	ParticleResources.h: Declaration of Cascade-only particle global resources.
	Shared resources (used by Niagara as well) live in
	Engine/Public/ParticleSharedResources.h.
=============================================================================*/

#pragma once

#include "CoreMinimal.h"
#include "RenderResource.h"
#include "ParticleSharedResources.h"

/** The size of the scratch vertex buffer. */
extern const int32 GParticleScratchVertexBufferSize;

/**
 * Vertex buffer containing texture coordinates for the eight corners of a sprite polygon (Cascade SubUV cutouts).
 */
class FParticleEightTexCoordVertexBuffer : public FVertexBuffer
{
public:
	virtual void InitRHI(FRHICommandListBase& RHICmdList) override;
};

extern TGlobalResource<FParticleEightTexCoordVertexBuffer> GParticleEightTexCoordVertexBuffer;

typedef FRHIShaderResourceView* FParticleShaderParamRef;
typedef FRHIBuffer* FParticleBufferParamRef;

/**
 * Scratch vertex buffer available for dynamic draw calls.
 */
class FParticleScratchVertexBuffer : public FVertexBuffer
{
public:

	FParticleShaderParamRef GetShaderParam();
	FParticleBufferParamRef GetBufferParam();

	virtual void InitRHI(FRHICommandListBase& RHICmdList) override;
	virtual void ReleaseRHI() override;

	static const uint32 Stride = sizeof(FVector4f);

private:

	/** SRV in to the buffer as an array of FVector4f values. */
	FShaderResourceViewRHIRef VertexBufferSRV_A32B32G32R32F;
};

/** The global scratch vertex buffer. */
extern TGlobalResource<FParticleScratchVertexBuffer> GParticleScratchVertexBuffer;
