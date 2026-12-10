// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

/*=============================================================================
	ParticleResources.cpp: Implementation of Cascade-only particle global
	resources. Shared resources live in Engine/Private/ParticleSharedResources.cpp.
=============================================================================*/

#include "ParticleResources.h"
#include "RHI.h"
#include "RHICommandList.h"

/** The size of the scratch vertex buffer. */
const int32 GParticleScratchVertexBufferSize = 64 * (1 << 10); // 64KB

/**
 * Creates a vertex buffer holding texture coordinates for eight corners of a polygon.
 */
void FParticleEightTexCoordVertexBuffer::InitRHI(FRHICommandListBase& RHICmdList)
{
	const FRHIBufferCreateDesc CreateDesc =
		FRHIBufferCreateDesc::CreateVertex<FVector2f>(TEXT("FParticleEightTexCoordVertexBuffer"), 8 * MAX_PARTICLES_PER_INSTANCE)
		.AddUsage(EBufferUsageFlags::Static)
		.SetInitialState(ERHIAccess::VertexOrIndexBuffer)
		.SetInitActionInitializer();

	TRHIBufferInitializer<FVector2f> Vertices = RHICmdList.CreateBufferInitializer(CreateDesc);

	for (uint32 SpriteIndex = 0; SpriteIndex < MAX_PARTICLES_PER_INSTANCE; ++SpriteIndex)
	{
		// The contents of this buffer does not matter, whenever it is used, cutout geometry will override
		Vertices[SpriteIndex*8 + 0] = FVector2f(0.0f, 0.0f);
		Vertices[SpriteIndex*8 + 1] = FVector2f(0.0f, 1.0f);
		Vertices[SpriteIndex*8 + 2] = FVector2f(1.0f, 1.0f);
		Vertices[SpriteIndex*8 + 3] = FVector2f(1.0f, 0.0f);
		Vertices[SpriteIndex*8 + 4] = FVector2f(1.0f, 0.0f);
		Vertices[SpriteIndex*8 + 5] = FVector2f(1.0f, 0.0f);
		Vertices[SpriteIndex*8 + 6] = FVector2f(1.0f, 0.0f);
		Vertices[SpriteIndex*8 + 7] = FVector2f(1.0f, 0.0f);
	}

	VertexBufferRHI = Vertices.Finalize();
}

/** Global particle texture coordinate vertex buffer. */
TGlobalResource<FParticleEightTexCoordVertexBuffer> GParticleEightTexCoordVertexBuffer;

/**
 * Creates a scratch vertex buffer available for dynamic draw calls.
 */
void FParticleScratchVertexBuffer::InitRHI(FRHICommandListBase& RHICmdList)
{
	// Create a scratch vertex buffer for injecting particles and rendering tiles.
	const FRHIBufferCreateDesc CreateDesc =
		FRHIBufferCreateDesc::CreateVertex(TEXT("FParticleScratchVertexBuffer"), GParticleScratchVertexBufferSize)
		.AddUsage(EBufferUsageFlags::Volatile | EBufferUsageFlags::ShaderResource)
		.DetermineInitialState();

	VertexBufferRHI = RHICmdList.CreateBuffer(CreateDesc);
	VertexBufferSRV_A32B32G32R32F = RHICmdList.CreateShaderResourceView(
		VertexBufferRHI,
		FRHIViewDesc::CreateBufferSRV()
			.SetType(FRHIViewDesc::EBufferType::Typed)
			.SetFormat(PF_A32B32G32R32F));
}

FParticleShaderParamRef FParticleScratchVertexBuffer::GetShaderParam()
{
	return VertexBufferSRV_A32B32G32R32F;
}

FParticleBufferParamRef FParticleScratchVertexBuffer::GetBufferParam()
{
	return VertexBufferRHI;
}

/** Release RHI resources. */
void FParticleScratchVertexBuffer::ReleaseRHI()
{
	VertexBufferSRV_A32B32G32R32F.SafeRelease();
	FVertexBuffer::ReleaseRHI();
}

/** The global scratch vertex buffer. */
TGlobalResource<FParticleScratchVertexBuffer> GParticleScratchVertexBuffer;
