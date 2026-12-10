// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "NiagaraGaussianSplatBuildSplats.h"

#include "DataDrivenShaderPlatformInfo.h"
#include "Modules/ModuleManager.h"
#include "RenderGraphBuilder.h"
#include "RenderGraphUtils.h"

static bool GNiagaraGaussianSplatShaderEnabled = false;

class FGaussianSplatNiagaraShaderModule : public IModuleInterface
{
public:
	virtual void StartupModule() override { GNiagaraGaussianSplatShaderEnabled = true; }
};

bool FNiagaraBuildGaussianSplatsCS::ShouldCompilePermutation(const FGlobalShaderPermutationParameters& Parameters)
{
	return GNiagaraGaussianSplatShaderEnabled && FDataDrivenShaderPlatformInfo::GetSupportsComputeFramework(Parameters.Platform);
}

void FNiagaraBuildGaussianSplatsCS::ModifyCompilationEnvironment(const FGlobalShaderPermutationParameters& Parameters, FShaderCompilerEnvironment& OutEnvironment)
{
	FGlobalShader::ModifyCompilationEnvironment(Parameters, OutEnvironment);
	OutEnvironment.SetDefine(TEXT("THREADGROUP_SIZE_1D"), ThreadGroupSize);
}

IMPLEMENT_GLOBAL_SHADER(FNiagaraBuildGaussianSplatsCS, "/Plugin/GaussianSplat/Private/NiagaraGaussianSplatBuildSplats.usf", "MainCS", SF_Compute);

class FNiagaraBuildGaussianSplatClustersCS : public FGlobalShader
{
	DECLARE_GLOBAL_SHADER(FNiagaraBuildGaussianSplatClustersCS);
	SHADER_USE_PARAMETER_STRUCT(FNiagaraBuildGaussianSplatClustersCS, FGlobalShader);

	BEGIN_SHADER_PARAMETER_STRUCT(FParameters, )
		SHADER_PARAMETER(uint32, NumSplats)
		SHADER_PARAMETER(uint32, BufferFormat)
		SHADER_PARAMETER(uint32, BufferStride)
		SHADER_PARAMETER(float, BoundsScale)
		SHADER_PARAMETER(FVector3f, ScaleScale)
		SHADER_PARAMETER(FVector3f, ScaleBias)
		SHADER_PARAMETER_RDG_BUFFER_SRV(ByteAddressBuffer, PositionBuffer)
		SHADER_PARAMETER_RDG_BUFFER_UAV(RWByteAddressBuffer, RWSplatBuffer)
		SHADER_PARAMETER_RDG_BUFFER_UAV(RWStructuredBuffer<FGaussianSplatCluster>, RWClusterBuffer)
	END_SHADER_PARAMETER_STRUCT()

	static bool ShouldCompilePermutation(const FGlobalShaderPermutationParameters& Parameters);
	static void ModifyCompilationEnvironment(const FGlobalShaderPermutationParameters& Parameters, FShaderCompilerEnvironment& OutEnvironment);
};

bool FNiagaraBuildGaussianSplatClustersCS::ShouldCompilePermutation(const FGlobalShaderPermutationParameters& Parameters)
{
	return GNiagaraGaussianSplatShaderEnabled && FDataDrivenShaderPlatformInfo::GetSupportsComputeFramework(Parameters.Platform);
}

void FNiagaraBuildGaussianSplatClustersCS::ModifyCompilationEnvironment(
	const FGlobalShaderPermutationParameters& Parameters,
	FShaderCompilerEnvironment& OutEnvironment
)
{
	FGlobalShader::ModifyCompilationEnvironment(Parameters, OutEnvironment);
	OutEnvironment.SetDefine(TEXT("SPLATS_PER_CLUSTER"), NiagaraGaussianSplat::SplatsPerCluster);
}

IMPLEMENT_GLOBAL_SHADER(FNiagaraBuildGaussianSplatClustersCS, "/Plugin/GaussianSplat/Private/NiagaraGaussianSplatBuildClusters.usf", "MainCS", SF_Compute);

bool NiagaraGaussianSplat::AddBuildClustersPass(
	FRDGBuilder& GraphBuilder,
	uint32 NumSplats,
	uint32 BufferFormat,
	uint32 BufferStride,
	float BoundsScale,
	const FVector3f& ScaleScale,
	const FVector3f& ScaleBias,
	FRDGBufferRef PositionBuffer,
	FRDGBufferRef SplatBuffer,
	FRDGBufferRef ClusterBuffer
)
{
	FGlobalShaderMap* ShaderMap = GetGlobalShaderMap(GMaxRHIShaderPlatform);
	if (!ShaderMap->HasShader(&FNiagaraBuildGaussianSplatClustersCS::GetStaticType(), 0))
	{
		return false;
	}

	FNiagaraBuildGaussianSplatClustersCS::FParameters* Parameters = GraphBuilder.AllocParameters<FNiagaraBuildGaussianSplatClustersCS::FParameters>();
	{
		Parameters->NumSplats = NumSplats;
		Parameters->BufferFormat = BufferFormat;
		Parameters->BufferStride = BufferStride;
		Parameters->BoundsScale = BoundsScale;
		Parameters->ScaleScale = ScaleScale;
		Parameters->ScaleBias = ScaleBias;
		Parameters->PositionBuffer = GraphBuilder.CreateSRV(PositionBuffer);
		Parameters->RWSplatBuffer = GraphBuilder.CreateUAV(SplatBuffer);
		Parameters->RWClusterBuffer = GraphBuilder.CreateUAV(ClusterBuffer);
	}
	const uint32 NumClusters = FMath::DivideAndRoundUp(NumSplats, NiagaraGaussianSplat::SplatsPerCluster);
	FComputeShaderUtils::AddPass(
		GraphBuilder,
		RDG_EVENT_NAME("NiagaraSplatWriter.BuildClusters(%u)", NumClusters),
		ERDGPassFlags::Compute,
		TShaderMapRef<FNiagaraBuildGaussianSplatClustersCS>(ShaderMap),
		Parameters,
		FComputeShaderUtils::GetGroupCountWrapped(int32(NumClusters))
	);
	return true;
}

IMPLEMENT_MODULE(FGaussianSplatNiagaraShaderModule, GaussianSplatNiagaraShader)
