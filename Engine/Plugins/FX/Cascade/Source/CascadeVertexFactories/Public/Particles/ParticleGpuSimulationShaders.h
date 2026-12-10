// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

/*==============================================================================
	ParticleGpuSimulationShaders.h: GPU particle sprite uniform buffer / shader /
	vertex factory declarations being migrated out of
	CascadeRuntime/Private/Particles/ParticleGpuSimulation.cpp so the
	IMPLEMENT_* registrations fire from CascadeVertexFactories (PostConfigInit).
	Migrated incrementally, one piece at a time.
==============================================================================*/

#include "CoreMinimal.h"
#include "FXSystem.h"
#include "GlobalDistanceFieldParameters.h"
#include "GlobalShader.h"
#include "SceneManagement.h"
#include "ShaderCompilerCore.h"
#include "ShaderParameterMacros.h"
#include "ShaderParameterStruct.h"
#include "UniformBuffer.h"

// --- FGPUSpriteEmitterUniformParameters (migrated from ParticleGpuSimulation.cpp ~line 726) ---

BEGIN_GLOBAL_SHADER_PARAMETER_STRUCT(FGPUSpriteEmitterUniformParameters, CASCADEVERTEXFACTORIES_API)
	SHADER_PARAMETER(FVector4f, ColorCurve)
	SHADER_PARAMETER(FVector4f, ColorScale)
	SHADER_PARAMETER(FVector4f, ColorBias)
	SHADER_PARAMETER(FVector4f, MiscCurve)
	SHADER_PARAMETER(FVector4f, MiscScale)
	SHADER_PARAMETER(FVector4f, MiscBias)
	SHADER_PARAMETER(FVector4f, SizeBySpeed)
	SHADER_PARAMETER(FVector4f, SubImageSize)
	SHADER_PARAMETER(FVector4f, TangentSelector)
	SHADER_PARAMETER(FVector3f, CameraFacingBlend)
	SHADER_PARAMETER(float, RemoveHMDRoll)
	SHADER_PARAMETER(float, RotationRateScale)
	SHADER_PARAMETER(float, RotationBias)
	SHADER_PARAMETER(float, CameraMotionBlurAmount)
	SHADER_PARAMETER(FVector2f, PivotOffset)
	SHADER_PARAMETER(float, UseVelocityForMotionBlur)
END_GLOBAL_SHADER_PARAMETER_STRUCT()

typedef TUniformBufferRef<FGPUSpriteEmitterUniformParameters> FGPUSpriteEmitterUniformBufferRef;

// --- FGPUSpriteEmitterDynamicUniformParameters (migrated from ParticleGpuSimulation.cpp ~line 752) ---

BEGIN_GLOBAL_SHADER_PARAMETER_STRUCT(FGPUSpriteEmitterDynamicUniformParameters, CASCADEVERTEXFACTORIES_API)
	SHADER_PARAMETER(FVector3f, LWCTile)
	SHADER_PARAMETER(FVector2f, LocalToWorldScale)
	SHADER_PARAMETER(float, EmitterInstRandom)
	SHADER_PARAMETER(FVector4f, AxisLockRight)
	SHADER_PARAMETER(FVector4f, AxisLockUp)
	SHADER_PARAMETER(FVector4f, DynamicColor)
	SHADER_PARAMETER(FVector4f, MacroUVParameters)
END_GLOBAL_SHADER_PARAMETER_STRUCT()

typedef TUniformBufferRef<FGPUSpriteEmitterDynamicUniformParameters> FGPUSpriteEmitterDynamicUniformBufferRef;

// --- FParticleSimulationParameters (migrated from ParticleGpuSimulation.cpp ~line 965) ---

BEGIN_GLOBAL_SHADER_PARAMETER_STRUCT(FParticleSimulationParameters, CASCADEVERTEXFACTORIES_API)
	SHADER_PARAMETER(FVector4f, AttributeCurve)
	SHADER_PARAMETER(FVector4f, AttributeCurveScale)
	SHADER_PARAMETER(FVector4f, AttributeCurveBias)
	SHADER_PARAMETER(FVector4f, AttributeScale)
	SHADER_PARAMETER(FVector4f, AttributeBias)
	SHADER_PARAMETER(FVector4f, MiscCurve)
	SHADER_PARAMETER(FVector4f, MiscScale)
	SHADER_PARAMETER(FVector4f, MiscBias)
	SHADER_PARAMETER(FVector3f, Acceleration)
	SHADER_PARAMETER(FVector3f, OrbitOffsetBase)
	SHADER_PARAMETER(FVector3f, OrbitOffsetRange)
	SHADER_PARAMETER(FVector3f, OrbitFrequencyBase)
	SHADER_PARAMETER(FVector3f, OrbitFrequencyRange)
	SHADER_PARAMETER(FVector3f, OrbitPhaseBase)
	SHADER_PARAMETER(FVector3f, OrbitPhaseRange)
	SHADER_PARAMETER(float, CollisionRadiusScale)
	SHADER_PARAMETER(float, CollisionRadiusBias)
	SHADER_PARAMETER(float, CollisionTimeBias)
	SHADER_PARAMETER(float, CollisionRandomSpread)
	SHADER_PARAMETER(float, CollisionRandomDistribution)
	SHADER_PARAMETER(float, OneMinusFriction)
END_GLOBAL_SHADER_PARAMETER_STRUCT()

typedef TUniformBufferRef<FParticleSimulationParameters> FParticleSimulationBufferRef;

// --- Maximum number of vector fields that can be evaluated at once (migrated from ParticleGpuSimulation.cpp ~line 104) ---

#if GPUPARTICLE_LOCAL_VF_ONLY
enum { MAX_VECTOR_FIELDS = 1 };
#else
enum { MAX_VECTOR_FIELDS = 4 };
#endif

// --- TILES_PER_INSTANCE (migrated from ParticleGpuSimulation.cpp ~line 97) ---
enum { TILES_PER_INSTANCE = 8 };

// --- EParticleCollisionShaderMode + IsParticleCollisionModeSupported (migrated from FXSystemPrivate.h) ---
enum EParticleCollisionShaderMode
{
	PCM_None,
	PCM_DepthBuffer,
	PCM_DistanceField,
};

extern CASCADEVERTEXFACTORIES_API bool IsParticleCollisionModeSupported(EShaderPlatform InPlatform, EParticleCollisionShaderMode InCollisionShaderMode);

// --- FVectorFieldUniformParameters (migrated from ParticleGpuSimulation.cpp ~line 1054) ---

BEGIN_GLOBAL_SHADER_PARAMETER_STRUCT(FVectorFieldUniformParameters, CASCADEVERTEXFACTORIES_API)
	SHADER_PARAMETER(int32, Count)
	SHADER_PARAMETER_ARRAY(FVector4f, WorldToVolumeTile, [MAX_VECTOR_FIELDS])
	SHADER_PARAMETER_ARRAY(FMatrix44f, WorldToVolume, [MAX_VECTOR_FIELDS])
	SHADER_PARAMETER_ARRAY(FMatrix44f, VolumeToWorld, [MAX_VECTOR_FIELDS])
	SHADER_PARAMETER_ARRAY(FVector4f, IntensityAndTightness, [MAX_VECTOR_FIELDS])
	SHADER_PARAMETER_ARRAY(FVector4f, VolumeSize, [MAX_VECTOR_FIELDS])
	SHADER_PARAMETER_ARRAY(FVector4f, TilingAxes, [MAX_VECTOR_FIELDS])
END_GLOBAL_SHADER_PARAMETER_STRUCT()

typedef TUniformBufferRef<FVectorFieldUniformParameters> FVectorFieldUniformBufferRef;

// --- FParticleInjectionParameters (migrated from ParticleGpuSimulation.cpp ~line 1649) ---

BEGIN_GLOBAL_SHADER_PARAMETER_STRUCT(FParticleInjectionParameters, CASCADEVERTEXFACTORIES_API)
	SHADER_PARAMETER(FVector2f, TexCoordScale)
	SHADER_PARAMETER(FVector2f, TilePageScale)
END_GLOBAL_SHADER_PARAMETER_STRUCT()

typedef TUniformBufferRef<FParticleInjectionParameters> FParticleInjectionBufferRef;

// --- FParticleSimVisualizeParameters (migrated from ParticleGpuSimulation.cpp ~line 1875) ---

BEGIN_GLOBAL_SHADER_PARAMETER_STRUCT(FParticleSimVisualizeParameters, CASCADEVERTEXFACTORIES_API)
	SHADER_PARAMETER(FVector4f, ScaleBias)
END_GLOBAL_SHADER_PARAMETER_STRUCT()

typedef TUniformBufferRef<FParticleSimVisualizeParameters> FParticleSimVisualizeBufferRef;

// --- FParticleBoundsParameters (migrated from ParticleGpuSimulation.cpp ~line 2111) ---

BEGIN_GLOBAL_SHADER_PARAMETER_STRUCT(FParticleBoundsParameters, CASCADEVERTEXFACTORIES_API)
	SHADER_PARAMETER(uint32, ChunksPerGroup)
	SHADER_PARAMETER(uint32, ExtraChunkCount)
	SHADER_PARAMETER(uint32, ParticleCount)
END_GLOBAL_SHADER_PARAMETER_STRUCT()

typedef TUniformBufferRef<FParticleBoundsParameters> FParticleBoundsUniformBufferRef;

// --- FGPUSpriteVertexFactory + shader parameters + vertex declaration (migrated from FXSystemPrivate.h ~line 108, ParticleGpuSimulation.cpp ~lines 730-952) ---

#include "ParticleVertexFactory.h"

class FGPUSpriteVertexFactory;
struct FGPUSpriteMeshDataUserData : public FOneFrameResource
{
	int32 SortedOffset = 0;
	FShaderResourceViewRHIRef SortedParticleIndicesSRV;
};

class FGPUSpriteVertexFactory : public FParticleVertexFactoryBase
{
	DECLARE_VERTEX_FACTORY_TYPE_API(FGPUSpriteVertexFactory, CASCADEVERTEXFACTORIES_API);

public:
	FGPUSpriteVertexFactory(ERHIFeatureLevel::Type InFeatureLevel)
		: FParticleVertexFactoryBase(InFeatureLevel)
	{
	}

	/** Emitter uniform buffer. */
	FRHIUniformBuffer* EmitterUniformBuffer;
	/** Emitter uniform buffer for dynamic parameters. */
	FUniformBufferRHIRef EmitterDynamicUniformBuffer;
	/** Buffer containing unsorted particle indices. */
	FRHIShaderResourceView* UnsortedParticleIndicesSRV;
	/** Texture containing positions for all particles. */
	FRHITexture* PositionTextureRHI;
	/** Texture containing velocities for all particles. */
	FRHITexture* VelocityTextureRHI;
	/** Texture containing attributes for all particles. */
	FRHITexture* AttributesTextureRHI;
	/** LWC tile offset, will be 0,0,0 for localspace emitters. */
	FVector3f LWCTile;
	/** Tile page offset factors associated with the GPU particle simulation resources. */
	FVector3f TilePageScale;

	FGPUSpriteVertexFactory()
		: FParticleVertexFactoryBase(PVFT_MAX, ERHIFeatureLevel::Num)
		, UnsortedParticleIndicesSRV(0)
		, PositionTextureRHI(nullptr)
		, VelocityTextureRHI(nullptr)
		, AttributesTextureRHI(nullptr)
		, LWCTile(FVector3f::ZeroVector)
		, TilePageScale(FVector3f::OneVector)
	{}

	CASCADEVERTEXFACTORIES_API virtual void InitRHI(FRHICommandListBase& RHICmdList) override;
	virtual bool RendersPrimitivesAsCameraFacingSprites() const override { return true; }

	void SetUnsortedParticleIndicesSRV(FRHIShaderResourceView* VertexBuffer)
	{
		UnsortedParticleIndicesSRV = VertexBuffer;
	}

	static bool ShouldCompilePermutation(const FVertexFactoryShaderPermutationParameters& Parameters);
	static void ModifyCompilationEnvironment(const FVertexFactoryShaderPermutationParameters& Parameters, FShaderCompilerEnvironment& OutEnvironment);
	static void GetPSOPrecacheVertexFetchElements(EVertexInputStreamType VertexInputStreamType, FVertexDeclarationElementList& Elements);
};

class FGPUSpriteVertexDeclaration : public FRenderResource
{
public:
	FVertexDeclarationRHIRef VertexDeclarationRHI;

	virtual void InitRHI(FRHICommandListBase& RHICmdList) override;
	virtual void ReleaseRHI() override
	{
		VertexDeclarationRHI.SafeRelease();
	}
};

extern CASCADEVERTEXFACTORIES_API TGlobalResource<FGPUSpriteVertexDeclaration> GGPUSpriteVertexDeclaration;

// --- FParticleTileVS + FParticleSimulationPsParameters + TParticleSimulationPS<> (migrated from ParticleGpuSimulation.cpp ~line 1018-1190) ---

BEGIN_SHADER_PARAMETER_STRUCT(FParticlePerFrameSimulationShaderParameters, )
	SHADER_PARAMETER(FVector4f, PointAttractor)
	SHADER_PARAMETER(FVector4f, PositionOffsetAndAttractorStrength)
	SHADER_PARAMETER(FVector2f, LocalToWorldScale)
	SHADER_PARAMETER(float, DeltaSeconds)
	SHADER_PARAMETER(int32, NumIterations)
	SHADER_PARAMETER(FVector3f, LWCTile)
END_SHADER_PARAMETER_STRUCT()

class FParticleTileVS : public FGlobalShader
{
public:
	DECLARE_EXPORTED_GLOBAL_SHADER(FParticleTileVS, CASCADEVERTEXFACTORIES_API);
	SHADER_USE_PARAMETER_STRUCT(FParticleTileVS, FGlobalShader)

	static bool ShouldCompilePermutation(const FGlobalShaderPermutationParameters& Parameters)
	{
		return SupportsGPUParticles(Parameters.Platform);
	}

	static void ModifyCompilationEnvironment(const FGlobalShaderPermutationParameters& Parameters, FShaderCompilerEnvironment& OutEnvironment)
	{
		FGlobalShader::ModifyCompilationEnvironment(Parameters, OutEnvironment);
		OutEnvironment.SetDefine(TEXT("TILES_PER_INSTANCE"), TILES_PER_INSTANCE);
	}

	BEGIN_SHADER_PARAMETER_STRUCT(FParameters, )
		SHADER_PARAMETER(FVector2f, TexCoordScale)
		SHADER_PARAMETER(FVector2f, TilePageScale)
		SHADER_PARAMETER_SRV(Buffer<float4>, TileOffsets)
	END_SHADER_PARAMETER_STRUCT()

	CASCADEVERTEXFACTORIES_API FParameters GetParameters(FRHIShaderResourceView* TileOffsetsRef, FVector2f TexCoordScale, FVector2f TilePageScale);
};

BEGIN_SHADER_PARAMETER_STRUCT(FParticleSimulationPsParameters, )
	SHADER_PARAMETER(float, CollisionDepthBounds)

	SHADER_PARAMETER_TEXTURE(Texture2D, PositionTexture)
	SHADER_PARAMETER_SAMPLER(SamplerState, PositionTextureSampler)
	SHADER_PARAMETER_TEXTURE(Texture2D, VelocityTexture)
	SHADER_PARAMETER_SAMPLER(SamplerState, VelocityTextureSampler)
	SHADER_PARAMETER_TEXTURE(Texture2D, AttributesTexture)
	SHADER_PARAMETER_SAMPLER(SamplerState, AttributesTextureSampler)
	SHADER_PARAMETER_TEXTURE(Texture2D, RenderAttributesTexture)
	SHADER_PARAMETER_SAMPLER(SamplerState, RenderAttributesTextureSampler)
	SHADER_PARAMETER_TEXTURE(Texture2D, CurveTexture)
	SHADER_PARAMETER_SAMPLER(SamplerState, CurveTextureSampler)

	SHADER_PARAMETER_TEXTURE_ARRAY(Texture3D, VectorFieldTextures, [MAX_VECTOR_FIELDS])
	SHADER_PARAMETER_SAMPLER_ARRAY(SamplerState, VectorFieldTexturesSampler, [MAX_VECTOR_FIELDS])

	SHADER_PARAMETER_STRUCT_INCLUDE(FParticlePerFrameSimulationShaderParameters, PerFrameParameters)
	SHADER_PARAMETER_STRUCT_INCLUDE(FGlobalDistanceFieldParameters2, GlobalDistanceFieldParameters)

	SHADER_PARAMETER_STRUCT_REF(FViewUniformShaderParameters, View)
	SHADER_PARAMETER_STRUCT_REF(FParticleSimulationParameters, ParticleSimulationParameters)
	SHADER_PARAMETER_STRUCT_REF(FVectorFieldUniformParameters, VectorFieldUniformParameters)
END_SHADER_PARAMETER_STRUCT()

template <EParticleCollisionShaderMode CollisionMode>
class TParticleSimulationPS : public FGlobalShader
{
public:
	DECLARE_EXPORTED_GLOBAL_SHADER(TParticleSimulationPS, CASCADEVERTEXFACTORIES_API);

	using FParameters = FParticleSimulationPsParameters;
	SHADER_USE_PARAMETER_STRUCT(TParticleSimulationPS, FGlobalShader)

	static bool ShouldCompilePermutation(const FGlobalShaderPermutationParameters& Parameters)
	{
		return SupportsGPUParticles(Parameters.Platform) && IsParticleCollisionModeSupported(Parameters.Platform, CollisionMode);
	}

	static void ModifyCompilationEnvironment(const FGlobalShaderPermutationParameters& Parameters, FShaderCompilerEnvironment& OutEnvironment)
	{
		FGlobalShader::ModifyCompilationEnvironment(Parameters, OutEnvironment);
		OutEnvironment.SetDefine(TEXT("PARTICLE_SIMULATION_PIXELSHADER"), 1);
		OutEnvironment.SetDefine(TEXT("MAX_VECTOR_FIELDS"), MAX_VECTOR_FIELDS);
		OutEnvironment.SetDefine(TEXT("DEPTH_BUFFER_COLLISION"), CollisionMode == PCM_DepthBuffer);
		OutEnvironment.SetDefine(TEXT("DISTANCE_FIELD_COLLISION"), CollisionMode == PCM_DistanceField);
		OutEnvironment.SetRenderTargetOutputFormat(0, PF_A32B32G32R32F);
	}
};

// --- FParticleInjectionVS + TParticleInjectionPS<bool> (migrated from ParticleGpuSimulation.cpp ~line 1623) ---

class FParticleSimulationResources;
struct FRHIBatchedShaderParameters;

class FParticleInjectionVS : public FGlobalShader
{
	DECLARE_EXPORTED_GLOBAL_SHADER(FParticleInjectionVS, CASCADEVERTEXFACTORIES_API);

public:

	static bool ShouldCompilePermutation(const FGlobalShaderPermutationParameters& Parameters)
	{
		return SupportsGPUParticles(Parameters.Platform);
	}

	FParticleInjectionVS()
	{
	}

	explicit FParticleInjectionVS(const ShaderMetaType::CompiledShaderInitializerType& Initializer)
		: FGlobalShader(Initializer)
	{
	}

	CASCADEVERTEXFACTORIES_API void SetParameters(FRHIBatchedShaderParameters& BatchedParameters, const FParticleInjectionParameters& Parameters);
};

template <bool StaticPropertiesOnly>
class TParticleInjectionPS : public FGlobalShader
{
	DECLARE_EXPORTED_GLOBAL_SHADER(TParticleInjectionPS, CASCADEVERTEXFACTORIES_API);

public:

	static bool ShouldCompilePermutation(const FGlobalShaderPermutationParameters& Parameters)
	{
		return SupportsGPUParticles(Parameters.Platform);
	}

	static void ModifyCompilationEnvironment(const FGlobalShaderPermutationParameters& Parameters, FShaderCompilerEnvironment& OutEnvironment)
	{
		FGlobalShader::ModifyCompilationEnvironment(Parameters, OutEnvironment);
		OutEnvironment.SetDefine(TEXT("STATIC_PROPERTIES_ONLY"), StaticPropertiesOnly);
		OutEnvironment.SetRenderTargetOutputFormat(0, StaticPropertiesOnly ? PF_A8R8G8B8 : PF_A32B32G32R32F);
	}

	TParticleInjectionPS()
	{
	}

	explicit TParticleInjectionPS(const ShaderMetaType::CompiledShaderInitializerType& Initializer)
		: FGlobalShader(Initializer)
	{
	}
};

// --- FParticleSimulationClearPS (migrated from ParticleGpuSimulation.cpp ~line 1155) ---

class FParticleSimulationClearPS : public FGlobalShader
{
	DECLARE_EXPORTED_GLOBAL_SHADER(FParticleSimulationClearPS, CASCADEVERTEXFACTORIES_API);

public:

	static bool ShouldCompilePermutation(const FGlobalShaderPermutationParameters& Parameters)
	{
		return SupportsGPUParticles(Parameters.Platform);
	}

	static void ModifyCompilationEnvironment(const FGlobalShaderPermutationParameters& Parameters, FShaderCompilerEnvironment& OutEnvironment)
	{
		FGlobalShader::ModifyCompilationEnvironment(Parameters, OutEnvironment);
		OutEnvironment.SetDefine(TEXT("PARTICLE_CLEAR_PIXELSHADER"), 1);
		OutEnvironment.SetRenderTargetOutputFormat(0, PF_A32B32G32R32F);
	}

	FParticleSimulationClearPS()
	{
	}

	explicit FParticleSimulationClearPS(const ShaderMetaType::CompiledShaderInitializerType& Initializer)
		: FGlobalShader(Initializer)
	{
	}
};

// --- FParticleSimVisualizeVS / PS (migrated from ParticleGpuSimulation.cpp ~line 1881) ---

class FParticleSimVisualizeVS : public FGlobalShader
{
public:
	DECLARE_EXPORTED_GLOBAL_SHADER(FParticleSimVisualizeVS, CASCADEVERTEXFACTORIES_API);
	SHADER_USE_PARAMETER_STRUCT(FParticleSimVisualizeVS, FGlobalShader)

	BEGIN_SHADER_PARAMETER_STRUCT(FParameters, )
		SHADER_PARAMETER_STRUCT_REF(FParticleSimVisualizeParameters, ParticleSimVisualizeParameters)
	END_GLOBAL_SHADER_PARAMETER_STRUCT()

	static bool ShouldCompilePermutation(const FGlobalShaderPermutationParameters& Parameters)
	{
		return SupportsGPUParticles(Parameters.Platform);
	}
};

class FParticleSimVisualizePS : public FGlobalShader
{
public:
	DECLARE_EXPORTED_GLOBAL_SHADER(FParticleSimVisualizePS, CASCADEVERTEXFACTORIES_API);
	SHADER_USE_PARAMETER_STRUCT(FParticleSimVisualizePS, FGlobalShader)

	BEGIN_SHADER_PARAMETER_STRUCT(FParameters, )
		SHADER_PARAMETER(int32, VisualizationMode)
		SHADER_PARAMETER_TEXTURE(Texture2D, PositionTexture)
		SHADER_PARAMETER_SAMPLER(SamplerState, PositionTextureSampler)
		SHADER_PARAMETER_TEXTURE(Texture2D, CurveTexture)
		SHADER_PARAMETER_SAMPLER(SamplerState, CurveTextureSampler)
	END_GLOBAL_SHADER_PARAMETER_STRUCT()

	static bool ShouldCompilePermutation(const FGlobalShaderPermutationParameters& Parameters)
	{
		return SupportsGPUParticles(Parameters.Platform);
	}
};

// --- FParticleBoundsCS (migrated from ParticleGpuSimulation.cpp ~line 2117) ---

#define PARTICLE_BOUNDS_THREADS 64

class FParticleBoundsCS : public FGlobalShader
{
public:
	DECLARE_EXPORTED_GLOBAL_SHADER(FParticleBoundsCS, CASCADEVERTEXFACTORIES_API);
	SHADER_USE_PARAMETER_STRUCT(FParticleBoundsCS, FGlobalShader)

	BEGIN_SHADER_PARAMETER_STRUCT(FParameters, )
		SHADER_PARAMETER(int32, TextureSizeX)
		SHADER_PARAMETER(int32, TextureSizeY)
		SHADER_PARAMETER(FVector2f, TilePageScale)
		SHADER_PARAMETER_UAV(RWBuffer<float4>, OutBounds)
		SHADER_PARAMETER_SRV(Buffer<float4>, InParticleIndices)
		SHADER_PARAMETER_TEXTURE(Texture2D, PositionTexture)

		SHADER_PARAMETER_STRUCT_REF(FParticleBoundsParameters, ParticleBoundsParameters)
	END_SHADER_PARAMETER_STRUCT()

	static bool ShouldCompilePermutation(const FGlobalShaderPermutationParameters& Parameters)
	{
		return IsFeatureLevelSupported(Parameters.Platform, ERHIFeatureLevel::SM5);
	}

	static void ModifyCompilationEnvironment(const FGlobalShaderPermutationParameters& Parameters, FShaderCompilerEnvironment& OutEnvironment)
	{
		FGlobalShader::ModifyCompilationEnvironment(Parameters, OutEnvironment);
		OutEnvironment.SetDefine(TEXT("THREAD_COUNT"), PARTICLE_BOUNDS_THREADS);
		OutEnvironment.CompilerFlags.Add(CFLAG_StandardOptimization);
	}
};
