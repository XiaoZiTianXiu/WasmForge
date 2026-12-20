// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "NNEHlslShadersBase.h"
#include "RenderGraphFwd.h"
#include "RenderGraphUtils.h"
#include "RHIGlobals.h"
#include "ShaderParameterUtils.h"

namespace UE::NNE::Internal { class FTensor; }

namespace UE::NNEHlslShaders::Internal
{

	class FCumSumConstants
	{
	public:
		static const int32 MAX_NUM_DIMENSIONS{ 8 };
		static const int32 THREADGROUP_SIZE{ 256 };
		static const int32 VALUES_PER_THREAD{ 12 };
		static const int32 INIT_THREADGROUP_SIZE{ 768 };
		static const int32 EXTRACT_THREADGROUP_SIZE{ 256 };
	};

	struct FPartitionDescriptor
	{
		int32 StatusFlag;
		float Aggregate;
		float InclusivePrefix;
		int32 PadToQWord;
	};

	class NNEHLSLSHADERS_API TInitCumSumCS : public FHlslShaderBase
	{
		DECLARE_GLOBAL_SHADER(TInitCumSumCS);
		SHADER_USE_PARAMETER_STRUCT(TInitCumSumCS, FHlslShaderBase)

		using FPermutationDomain = TShaderPermutationDomain<>;

	public:

		BEGIN_SHADER_PARAMETER_STRUCT(FParameters, )
			SHADER_PARAMETER(uint32, NumThreadGroupsPerScan)
			SHADER_PARAMETER(uint32, NumThreadGroupsY)
			SHADER_PARAMETER(uint32, NumThreadGroupsZ)
			SHADER_PARAMETER(uint32, NumInitThreadGroups)
			SHADER_PARAMETER_RDG_BUFFER_UAV(RWStructuredBuffer<uint32>, GlobalPartitionIndex)
			SHADER_PARAMETER_RDG_BUFFER_UAV(RWStructuredBuffer<FPartitionDescriptor>, PartitionDescriptor)
		END_SHADER_PARAMETER_STRUCT()

		static void ModifyCompilationEnvironment(const FGlobalShaderPermutationParameters& InParameters, FShaderCompilerEnvironment& OutEnvironment);
	};

	class NNEHLSLSHADERS_API TCumSumCS : public FHlslShaderBase
	{
		DECLARE_GLOBAL_SHADER(TCumSumCS);
		SHADER_USE_PARAMETER_STRUCT(TCumSumCS, FHlslShaderBase)

		using FPermutationDomain = TShaderPermutationDomain<>;

	public:

		BEGIN_SHADER_PARAMETER_STRUCT(FParameters, )
			SHADER_PARAMETER(uint32, NumThreadGroupsPerScan)
			SHADER_PARAMETER(uint32, NumThreadGroupsY)
			SHADER_PARAMETER(uint32, NumThreadGroupsZ)
			SHADER_PARAMETER(uint32, NumScanValues)
			SHADER_PARAMETER(uint32, Axis)
			SHADER_PARAMETER(uint32, AxisStride)
			SHADER_PARAMETER_RDG_BUFFER_SRV(Buffer<float>, Input)
			SHADER_PARAMETER_RDG_BUFFER_UAV(RWBuffer<float>, Output)
			SHADER_PARAMETER_ARRAY(FUintVector4, TensorInfo, [FCumSumConstants::MAX_NUM_DIMENSIONS])
			SHADER_PARAMETER_RDG_BUFFER_UAV(RWStructuredBuffer<uint32>, GlobalPartitionIndex)
			SHADER_PARAMETER_RDG_BUFFER_UAV(RWStructuredBuffer<FPartitionDescriptor>, PartitionDescriptor)
		END_SHADER_PARAMETER_STRUCT()

		static void ModifyCompilationEnvironment(const FGlobalShaderPermutationParameters& InParameters, FShaderCompilerEnvironment& OutEnvironment);
	};

	class NNEHLSLSHADERS_API TCumSumExtractPartialsCS : public FHlslShaderBase
	{
		DECLARE_GLOBAL_SHADER(TCumSumExtractPartialsCS);
		SHADER_USE_PARAMETER_STRUCT(TCumSumExtractPartialsCS, FHlslShaderBase)

		using FPermutationDomain = TShaderPermutationDomain<>;

	public:

		BEGIN_SHADER_PARAMETER_STRUCT(FParameters, )
			SHADER_PARAMETER(uint32, TotalCount)
			SHADER_PARAMETER(uint32, NumExtractThreadGroups)
			SHADER_PARAMETER_RDG_BUFFER_SRV(StructuredBuffer<FPartitionDescriptor>, PartitionDescriptor)
			SHADER_PARAMETER_RDG_BUFFER_UAV(RWBuffer<float>, OutPartials)
		END_SHADER_PARAMETER_STRUCT()

		static bool ShouldCompilePermutation(const FGlobalShaderPermutationParameters& Parameters);
		static void ModifyCompilationEnvironment(const FGlobalShaderPermutationParameters& InParameters, FShaderCompilerEnvironment& OutEnvironment);
	};

	class NNEHLSLSHADERS_API TCumSumScanPartialsCS : public FHlslShaderBase
	{
		DECLARE_GLOBAL_SHADER(TCumSumScanPartialsCS);
		SHADER_USE_PARAMETER_STRUCT(TCumSumScanPartialsCS, FHlslShaderBase)

		using FPermutationDomain = TShaderPermutationDomain<>;

	public:

		BEGIN_SHADER_PARAMETER_STRUCT(FParameters, )
			SHADER_PARAMETER(uint32, NumThreadGroupsPerScan)
			SHADER_PARAMETER(uint32, NumThreadGroupsY)
			SHADER_PARAMETER(uint32, NumThreadGroupsZ)
			SHADER_PARAMETER(uint32, NumScanValues)
			SHADER_PARAMETER_RDG_BUFFER_SRV(Buffer<float>, Input)
			SHADER_PARAMETER_RDG_BUFFER_UAV(RWBuffer<float>, Output)
			SHADER_PARAMETER_RDG_BUFFER_UAV(RWBuffer<float>, OutBlockTotals)
		END_SHADER_PARAMETER_STRUCT()

		static bool ShouldCompilePermutation(const FGlobalShaderPermutationParameters& Parameters);
		static void ModifyCompilationEnvironment(const FGlobalShaderPermutationParameters& InParameters, FShaderCompilerEnvironment& OutEnvironment);
	};

	class NNEHLSLSHADERS_API TCumSumAddPartialsCS : public FHlslShaderBase
	{
		DECLARE_GLOBAL_SHADER(TCumSumAddPartialsCS);
		SHADER_USE_PARAMETER_STRUCT(TCumSumAddPartialsCS, FHlslShaderBase)

		using FPermutationDomain = TShaderPermutationDomain<>;

	public:

		BEGIN_SHADER_PARAMETER_STRUCT(FParameters, )
			SHADER_PARAMETER(uint32, NumThreadGroupsPerScan)
			SHADER_PARAMETER(uint32, NumThreadGroupsY)
			SHADER_PARAMETER(uint32, NumThreadGroupsZ)
			SHADER_PARAMETER(uint32, NumScanValues)
			SHADER_PARAMETER(uint32, AxisStride)
			SHADER_PARAMETER(uint32, bContiguousScans)
			SHADER_PARAMETER_RDG_BUFFER_SRV(Buffer<float>, PartialPrefixes)
			SHADER_PARAMETER_RDG_BUFFER_UAV(RWBuffer<float>, Output)
		END_SHADER_PARAMETER_STRUCT()

		static bool ShouldCompilePermutation(const FGlobalShaderPermutationParameters& Parameters);
		static void ModifyCompilationEnvironment(const FGlobalShaderPermutationParameters& InParameters, FShaderCompilerEnvironment& OutEnvironment);
	};
} // UE::NNEHlslShaders::Internal