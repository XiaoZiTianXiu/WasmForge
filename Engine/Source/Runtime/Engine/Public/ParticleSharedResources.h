// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

/*=============================================================================
	ParticleSharedResources.h: Declaration of particle global resources shared
	between Cascade and Niagara.
=============================================================================*/

#pragma once

#include "CoreMinimal.h"
#include "RenderResource.h"

/** The number of sprites to support per-instanced draw. */
enum { MAX_PARTICLES_PER_INSTANCE = 16 };

/**
 * Vertex buffer containing texture coordinates for the four corners of a sprite.
 */
class FParticleTexCoordVertexBuffer : public FVertexBuffer
{
public:
	ENGINE_API virtual void InitRHI(FRHICommandListBase& RHICmdList) override;
};

/** Global particle texture coordinate vertex buffer. */
extern ENGINE_API TGlobalResource<FParticleTexCoordVertexBuffer> GParticleTexCoordVertexBuffer;

/**
 * Index buffer for drawing an individual sprite.
 */
class FParticleIndexBuffer : public FIndexBuffer
{
public:
	ENGINE_API virtual void InitRHI(FRHICommandListBase& RHICmdList) override;
};

/** Global particle index buffer. */
extern ENGINE_API TGlobalResource<FParticleIndexBuffer> GParticleIndexBuffer;

/**
 * Index buffer for drawing an individual eight-vertex sprite polygon (SubUV cutouts).
 */
class FSixTriangleParticleIndexBuffer : public FIndexBuffer
{
public:
	ENGINE_API virtual void InitRHI(FRHICommandListBase& RHICmdList) override;
};

/** Global six-triangle particle index buffer. */
extern ENGINE_API TGlobalResource<FSixTriangleParticleIndexBuffer> GSixTriangleParticleIndexBuffer;

/**
 * Null dynamic-parameter vertex buffer used when a mesh has no dynamic-parameter component
 * (set with a stride of 0).
 */
class FNullDynamicParameterVertexBuffer : public FVertexBuffer
{
public:
	ENGINE_API virtual void InitRHI(FRHICommandListBase& RHICmdList) override;
};

/** The global null color vertex buffer, which is set with a stride of 0 on meshes without a color component. */
extern ENGINE_API TGlobalResource<FNullDynamicParameterVertexBuffer> GNullDynamicParameterVertexBuffer;
