// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "NiagaraCommon.h"
#include "NiagaraStatelessSimulationShader.h"

#include "NiagaraStatelessModuleShaderParameters.h"

#include "RenderGraphFwd.h"
#include "ShaderParameterStruct.h"

namespace NiagaraStateless
{
	#define STATELESS_MODULE_COMBINE2(A, B) A##B
	#define STATELESS_MODULE_COMBINE(A, B) STATELESS_MODULE_COMBINE2(A, B)
	#define ADD_STATELESS_MODULE(NAME) SHADER_PARAMETER_STRUCT_INCLUDE(NAME, STATELESS_MODULE_COMBINE(ModuleParam,__LINE__))

	class FSimulationShaderDefaultCS : public FSimulationShader
	{
	public:
		static int32 constexpr NumOutputComponents = 29;

		DECLARE_EXPORTED_GLOBAL_SHADER(FSimulationShaderDefaultCS, NIAGARASHADER_API);
		SHADER_USE_PARAMETER_STRUCT(FSimulationShaderDefaultCS, FSimulationShader);

		static void ModifyCompilationEnvironment(const FGlobalShaderPermutationParameters& Parameters, FShaderCompilerEnvironment& OutEnvironment)
		{
			FSimulationShader::ModifyCompilationEnvironment(Parameters, OutEnvironment);
			OutEnvironment.SetDefine(TEXT("NIAGARA_STATELESS_NUM_OUTPUT_COMPONENTS"), NumOutputComponents);
		}

		BEGIN_SHADER_PARAMETER_STRUCT(FParameters, NIAGARASHADER_API)
			SHADER_PARAMETER_STRUCT_INCLUDE(FCommonShaderParameters, CommonParameters)
			// Initialize Modules
			ADD_STATELESS_MODULE(FInitializeParticleModule_ShaderParameters)
			ADD_STATELESS_MODULE(FInitialMeshOrientationModule_ShaderParameters)
			ADD_STATELESS_MODULE(FShapeLocationModule_ShaderParameters)
			// Pre Solve Modules
			ADD_STATELESS_MODULE(FSolveVelocitiesAndForcesModule_ShaderParameters)
			// Post Solve Modules
			ADD_STATELESS_MODULE(FCameraOffsetModule_ShaderParameters)
			ADD_STATELESS_MODULE(FDynamicMaterialParametersModule_ShaderParameters)
			ADD_STATELESS_MODULE(FMeshIndexModule_ShaderParameters)
			ADD_STATELESS_MODULE(FMeshRotationRateModule_ShaderParameters)
			ADD_STATELESS_MODULE(FScaleColorModule_ShaderParameters)
			ADD_STATELESS_MODULE(FScaleRibbonWidthModule_ShaderParameters)
			ADD_STATELESS_MODULE(FScaleSpriteSizeModule_ShaderParameters)
			ADD_STATELESS_MODULE(FScaleSpriteSizeBySpeedModule_ShaderParameters)
			ADD_STATELESS_MODULE(FScaleMeshSizeModule_ShaderParameters)
			ADD_STATELESS_MODULE(FScaleMeshSizeBySpeedModule_ShaderParameters)
			ADD_STATELESS_MODULE(FSpriteFacingAndAlignmentModule_ShaderParameters)
			ADD_STATELESS_MODULE(FSpriteRotationRateModule_ShaderParameters)
			ADD_STATELESS_MODULE(FSubUVAnimationModule_ShaderParameters)
			SHADER_PARAMETER_SCALAR_ARRAY(int32, ParticleOutputComponents, [NumOutputComponents])
		END_SHADER_PARAMETER_STRUCT()
	};

	#undef ADD_STATELESS_MODULE
	#undef STATELESS_MODULE_COMBINE
	#undef STATELESS_MODULE_COMBINE2
}
