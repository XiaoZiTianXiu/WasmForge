// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

/*==============================================================================
	ParticleGpuSimulationShaders.cpp: IMPLEMENT_* registrations for GPU particle
	sprite shader types being migrated out of ParticleGpuSimulation.cpp. Loaded
	at PostConfigInit so registrations fire before AreShaderTypesInitialized() locks.
==============================================================================*/

#include "Particles/ParticleGpuSimulationShaders.h"
#include "Particles/ParticleCurveTexture.h"
#include "DataDrivenShaderPlatformInfo.h"
#include "GlobalRenderResources.h"
#include "MeshDrawShaderBindings.h"
#include "MeshMaterialShader.h"
#include "ParticleSharedResources.h"
#include "PipelineStateCache.h"
#include "RHIStaticStates.h"
#include "SceneView.h"
#include "ShaderParameterUtils.h"

bool IsParticleCollisionModeSupported(EShaderPlatform InPlatform, EParticleCollisionShaderMode InCollisionShaderMode)
{
	switch (InCollisionShaderMode)
	{
	case PCM_None:
		return true;
	case PCM_DepthBuffer:
		return IsFeatureLevelSupported(InPlatform, ERHIFeatureLevel::SM5);
	case PCM_DistanceField:
		return FDataDrivenShaderPlatformInfo::GetSupportsDistanceFields(InPlatform);
	}
	check(0);
	return IsFeatureLevelSupported(InPlatform, ERHIFeatureLevel::SM5);
}


IMPLEMENT_GLOBAL_SHADER_PARAMETER_STRUCT(FGPUSpriteEmitterUniformParameters, "EmitterUniforms");
IMPLEMENT_GLOBAL_SHADER_PARAMETER_STRUCT(FGPUSpriteEmitterDynamicUniformParameters, "EmitterDynamicUniforms");
IMPLEMENT_GLOBAL_SHADER_PARAMETER_STRUCT(FParticleSimulationParameters, "Simulation");
IMPLEMENT_GLOBAL_SHADER_PARAMETER_STRUCT(FVectorFieldUniformParameters, "VectorFields");
IMPLEMENT_GLOBAL_SHADER_PARAMETER_STRUCT(FParticleInjectionParameters, "ParticleInjection");
IMPLEMENT_GLOBAL_SHADER_PARAMETER_STRUCT(FParticleSimVisualizeParameters, "PSV");
IMPLEMENT_GLOBAL_SHADER_PARAMETER_STRUCT(FParticleBoundsParameters, "ParticleBounds");

IMPLEMENT_SHADER_TYPE(, FParticleTileVS, TEXT("/Plugin/FX/Cascade/Private/ParticleSimulationShader.usf"), TEXT("VertexMain"), SF_Vertex);
IMPLEMENT_SHADER_TYPE(template<>, TParticleSimulationPS<PCM_None>, TEXT("/Plugin/FX/Cascade/Private/ParticleSimulationShader.usf"), TEXT("PixelMain"), SF_Pixel);
IMPLEMENT_SHADER_TYPE(template<>, TParticleSimulationPS<PCM_DepthBuffer>, TEXT("/Plugin/FX/Cascade/Private/ParticleSimulationShader.usf"), TEXT("PixelMain"), SF_Pixel);
IMPLEMENT_SHADER_TYPE(template<>, TParticleSimulationPS<PCM_DistanceField>, TEXT("/Plugin/FX/Cascade/Private/ParticleSimulationShader.usf"), TEXT("PixelMain"), SF_Pixel);
IMPLEMENT_SHADER_TYPE(, FParticleInjectionVS, TEXT("/Plugin/FX/Cascade/Private/ParticleInjectionShader.usf"), TEXT("VertexMain"), SF_Vertex);
IMPLEMENT_SHADER_TYPE(template<>, TParticleInjectionPS<false>, TEXT("/Plugin/FX/Cascade/Private/ParticleInjectionShader.usf"), TEXT("PixelMain"), SF_Pixel);
IMPLEMENT_SHADER_TYPE(template<>, TParticleInjectionPS<true>, TEXT("/Plugin/FX/Cascade/Private/ParticleInjectionShader.usf"), TEXT("PixelMain"), SF_Pixel);
IMPLEMENT_SHADER_TYPE(, FParticleSimulationClearPS, TEXT("/Plugin/FX/Cascade/Private/ParticleSimulationShader.usf"), TEXT("PixelMain"), SF_Pixel);
IMPLEMENT_SHADER_TYPE(, FParticleSimVisualizeVS, TEXT("/Plugin/FX/Cascade/Private/ParticleSimVisualizeShader.usf"), TEXT("VertexMain"), SF_Vertex);
IMPLEMENT_SHADER_TYPE(, FParticleSimVisualizePS, TEXT("/Plugin/FX/Cascade/Private/ParticleSimVisualizeShader.usf"), TEXT("PixelMain"), SF_Pixel);
IMPLEMENT_SHADER_TYPE(, FParticleBoundsCS, TEXT("/Plugin/FX/Cascade/Private/ParticleBoundsShader.usf"), TEXT("ComputeParticleBounds"), SF_Compute);

FParticleTileVS::FParameters FParticleTileVS::GetParameters(FRHIShaderResourceView* TileOffsetsRef, FVector2f TexCoordScale, FVector2f TilePageScale)
{
	FParameters Result{};
	Result.TexCoordScale = TexCoordScale;
	Result.TilePageScale = TilePageScale;
	Result.TileOffsets = TileOffsetsRef;
	return Result;
}

void FParticleInjectionVS::SetParameters(FRHIBatchedShaderParameters& BatchedParameters, const FParticleInjectionParameters& Parameters)
{
	FParticleInjectionBufferRef UniformBuffer = FParticleInjectionBufferRef::CreateUniformBufferImmediate(Parameters, UniformBuffer_SingleDraw);
	SetUniformBufferParameter(BatchedParameters, GetUniformBufferParameter<FParticleInjectionParameters>(), UniformBuffer);
}

// ============================================================================
// FGPUSpriteVertexFactory + shader parameters + vertex declaration
// (migrated from CascadeRuntime/Private/Particles/ParticleGpuSimulation.cpp)
// ============================================================================

void FGPUSpriteVertexDeclaration::InitRHI(FRHICommandListBase& RHICmdList)
{
	FVertexDeclarationElementList Elements;
	Elements.Add(FVertexElement(0, 0, VET_Float2, 0, sizeof(FVector2f), false));
	VertexDeclarationRHI = PipelineStateCache::GetOrCreateVertexDeclaration(Elements);
}

TGlobalResource<FGPUSpriteVertexDeclaration> GGPUSpriteVertexDeclaration;

class FGPUSpriteVertexFactoryShaderParametersVS : public FVertexFactoryShaderParameters
{
	DECLARE_TYPE_LAYOUT(FGPUSpriteVertexFactoryShaderParametersVS, NonVirtual);
public:
	void Bind(const FShaderParameterMap& ParameterMap)
	{
		ParticleIndices.Bind(ParameterMap, TEXT("ParticleIndices"));
		ParticleIndicesOffset.Bind(ParameterMap, TEXT("ParticleIndicesOffset"));
		TilePageScale.Bind(ParameterMap, TEXT("TilePageScale"));
		PositionTexture.Bind(ParameterMap, TEXT("PositionTexture"));
		PositionTextureSampler.Bind(ParameterMap, TEXT("PositionTextureSampler"));
		VelocityTexture.Bind(ParameterMap, TEXT("VelocityTexture"));
		VelocityTextureSampler.Bind(ParameterMap, TEXT("VelocityTextureSampler"));
		AttributesTexture.Bind(ParameterMap, TEXT("AttributesTexture"));
		AttributesTextureSampler.Bind(ParameterMap, TEXT("AttributesTextureSampler"));
		CurveTexture.Bind(ParameterMap, TEXT("CurveTexture"));
		CurveTextureSampler.Bind(ParameterMap, TEXT("CurveTextureSampler"));
	}

	void GetElementShaderBindings(
		const FSceneInterface* Scene,
		const FSceneView* View,
		const FMeshMaterialShader* Shader,
		const EVertexInputStreamType InputStreamType,
		ERHIFeatureLevel::Type FeatureLevel,
		const FVertexFactory* VertexFactory,
		const FMeshBatchElement& BatchElement,
		class FMeshDrawSingleShaderBindings& ShaderBindings,
		FVertexInputStreamArray& VertexStreams) const
	{
		FGPUSpriteVertexFactory* GPUVF = (FGPUSpriteVertexFactory*)VertexFactory;
		FRHISamplerState* SamplerStatePoint = TStaticSamplerState<SF_Point>::GetRHI();
		FRHISamplerState* SamplerStateLinear = TStaticSamplerState<SF_Bilinear>::GetRHI();
		ShaderBindings.Add(Shader->GetUniformBufferParameter<FGPUSpriteEmitterUniformParameters>(), GPUVF->EmitterUniformBuffer);
		ShaderBindings.Add(Shader->GetUniformBufferParameter<FGPUSpriteEmitterDynamicUniformParameters>(), GPUVF->EmitterDynamicUniformBuffer);

		const FGPUSpriteMeshDataUserData* UserData = reinterpret_cast<const FGPUSpriteMeshDataUserData*>(BatchElement.UserData);
		if (UserData != nullptr)
		{
			ShaderBindings.Add(ParticleIndices, UserData->SortedParticleIndicesSRV);
			ShaderBindings.Add(ParticleIndicesOffset, UserData->SortedOffset);
		}
		else
		{
			ShaderBindings.Add(ParticleIndices, GPUVF->UnsortedParticleIndicesSRV ? GPUVF->UnsortedParticleIndicesSRV : (FRHIShaderResourceView*)GNullColorVertexBuffer.VertexBufferSRV);
			ShaderBindings.Add(ParticleIndicesOffset, 0);
		}

		ShaderBindings.AddTexture(PositionTexture, PositionTextureSampler, SamplerStatePoint, GPUVF->PositionTextureRHI);
		ShaderBindings.AddTexture(VelocityTexture, VelocityTextureSampler, SamplerStatePoint, GPUVF->VelocityTextureRHI);
		ShaderBindings.AddTexture(AttributesTexture, AttributesTextureSampler, SamplerStatePoint, GPUVF->AttributesTextureRHI);
		ShaderBindings.AddTexture(CurveTexture, CurveTextureSampler, SamplerStateLinear, GParticleCurveTexture.GetCurveTexture());
		ShaderBindings.Add(TilePageScale, GPUVF->TilePageScale);
	}
private:
	LAYOUT_FIELD(FShaderResourceParameter, ParticleIndices);
	LAYOUT_FIELD(FShaderParameter, ParticleIndicesOffset);
	LAYOUT_FIELD(FShaderParameter, TilePageScale);
	LAYOUT_FIELD(FShaderResourceParameter, PositionTexture);
	LAYOUT_FIELD(FShaderResourceParameter, PositionTextureSampler);
	LAYOUT_FIELD(FShaderResourceParameter, VelocityTexture);
	LAYOUT_FIELD(FShaderResourceParameter, VelocityTextureSampler);
	LAYOUT_FIELD(FShaderResourceParameter, AttributesTexture);
	LAYOUT_FIELD(FShaderResourceParameter, AttributesTextureSampler);
	LAYOUT_FIELD(FShaderResourceParameter, CurveTexture);
	LAYOUT_FIELD(FShaderResourceParameter, CurveTextureSampler);
};

IMPLEMENT_TYPE_LAYOUT(FGPUSpriteVertexFactoryShaderParametersVS);

class FGPUSpriteVertexFactoryShaderParametersPS : public FVertexFactoryShaderParameters
{
	DECLARE_TYPE_LAYOUT(FGPUSpriteVertexFactoryShaderParametersPS, NonVirtual);
public:
	void GetElementShaderBindings(
		const FSceneInterface* Scene,
		const FSceneView* View,
		const FMeshMaterialShader* Shader,
		const EVertexInputStreamType InputStreamType,
		ERHIFeatureLevel::Type FeatureLevel,
		const FVertexFactory* VertexFactory,
		const FMeshBatchElement& BatchElement,
		class FMeshDrawSingleShaderBindings& ShaderBindings,
		FVertexInputStreamArray& VertexStreams) const
	{
		FGPUSpriteVertexFactory* GPUVF = (FGPUSpriteVertexFactory*)VertexFactory;
		ShaderBindings.Add(Shader->GetUniformBufferParameter<FGPUSpriteEmitterDynamicUniformParameters>(), GPUVF->EmitterDynamicUniformBuffer);
	}
};

IMPLEMENT_TYPE_LAYOUT(FGPUSpriteVertexFactoryShaderParametersPS);

void FGPUSpriteVertexFactory::GetPSOPrecacheVertexFetchElements(EVertexInputStreamType VertexInputStreamType, FVertexDeclarationElementList& Elements)
{
	GGPUSpriteVertexDeclaration.VertexDeclarationRHI->GetInitializer(Elements);
}

void FGPUSpriteVertexFactory::InitRHI(FRHICommandListBase& RHICmdList)
{
	FVertexStream Stream;

	check(Streams.Num() == 0);

	Stream.VertexBuffer = &GParticleTexCoordVertexBuffer;
	Stream.Stride = sizeof(FVector2f);
	Stream.Offset = 0;
	Streams.Add(Stream);

	SetDeclaration(GGPUSpriteVertexDeclaration.VertexDeclarationRHI);
}

bool FGPUSpriteVertexFactory::ShouldCompilePermutation(const FVertexFactoryShaderPermutationParameters& Parameters)
{
	return (Parameters.MaterialParameters.bIsUsedWithParticleSprites || Parameters.MaterialParameters.bIsSpecialEngineMaterial) && SupportsGPUParticles(Parameters.Platform);
}

void FGPUSpriteVertexFactory::ModifyCompilationEnvironment(const FVertexFactoryShaderPermutationParameters& Parameters, FShaderCompilerEnvironment& OutEnvironment)
{
	FParticleVertexFactoryBase::ModifyCompilationEnvironment(Parameters, OutEnvironment);
	OutEnvironment.SetDefine(TEXT("PARTICLES_PER_INSTANCE"), MAX_PARTICLES_PER_INSTANCE);
	OutEnvironment.SetDefine(TEXT("PARTICLE_SPRITE_FACTORY"), TEXT("1"));
}

IMPLEMENT_VERTEX_FACTORY_PARAMETER_TYPE(FGPUSpriteVertexFactory, SF_Vertex, FGPUSpriteVertexFactoryShaderParametersVS);
IMPLEMENT_VERTEX_FACTORY_PARAMETER_TYPE(FGPUSpriteVertexFactory, SF_Pixel, FGPUSpriteVertexFactoryShaderParametersPS);
IMPLEMENT_VERTEX_FACTORY_TYPE(FGPUSpriteVertexFactory, "/Plugin/FX/Cascade/Private/ParticleGPUSpriteVertexFactory.ush",
	  EVertexFactoryFlags::UsedWithMaterials
	| EVertexFactoryFlags::SupportsDynamicLighting
	| EVertexFactoryFlags::SupportsPSOPrecaching
);
