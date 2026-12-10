// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

/*==============================================================================
	ParticleSimulationGPUGlobals.cpp: Globals + CVars for GPU particle simulation
	texture/tile sizing. Hosted here (in CascadeVertexFactories) so they are
	available before CascadeRuntime loads — needed by shader registration code
	in this module that runs at static-init time.
==============================================================================*/

#include "CoreMinimal.h"
#include "Particles/ParticleSimulationGPU.h"
#include "HAL/IConsoleManager.h"
#include "ParticleHelper.h"

DEFINE_LOG_CATEGORY(LogParticles);

int32 GParticleSimulationTextureSizeX = 1024;
static FAutoConsoleVariableRef CVarParticleSimulationSizeX(
	TEXT("fx.GPUSimulationTextureSizeX"),
	GParticleSimulationTextureSizeX,
	TEXT("GPU Particle simulation texture X dimension (default=1024); set in project renderer settings, potentially overridden by device profile."),
	ECVF_ReadOnly
);

int32 GParticleSimulationTextureSizeY = 1024;
static FAutoConsoleVariableRef CVarParticleSimulationSizeY(
	TEXT("fx.GPUSimulationTextureSizeY"),
	GParticleSimulationTextureSizeY,
	TEXT("GPU Particle simulation texture Y dimension (default=1024); set in project renderer settings, potentially overridden by device profile."),
	ECVF_ReadOnly
);

const int32 GParticleSimulationTileSize = 4;
const int32 GParticlesPerTile = GParticleSimulationTileSize * GParticleSimulationTileSize;

/** Tile size must be power-of-two and <= each dimension of the simulation texture. */
static_assert((GParticleSimulationTileSize & (GParticleSimulationTileSize - 1)) == 0, "Particle simulation tile size is not a power of two.");
