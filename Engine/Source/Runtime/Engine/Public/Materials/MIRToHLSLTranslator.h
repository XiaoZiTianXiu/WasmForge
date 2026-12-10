// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Materials/MIR/MIRCommon.h"

#if WITH_EDITOR

// Used to translate a generated Material MIR module into the material HLSL shader.
struct FMaterialIRToHLSLTranslation
{
	// The Material IR module, which contains the intermediate representation of the material graph.
	const MIR::FModule* Module{};

	// The material being translated.
	const FMaterial* Material{};
	
	// The set of static parameters assignements.
	const FStaticParameterSet* StaticParameters{};
	
	// The translation target platform.
	const ITargetPlatform* TargetPlatform{};
	
	// Executes the translation process, filling the material shader template parameters in OutShaderParameters and configuring OutEnvironment for shader compilation.
	// After this call, interpolate the MaterialTemplate shader with the list of parameters to get the final HLSL shader.
	void Run(TMap<FString, FString>& OutShaderParameters, FShaderCompilerEnvironment& OutEnvironment);
};

// Returns the HLSL name of the material uniform buffer for the given shader stage.
inline const TCHAR* GetMaterialUBName(MIR::EStage Stage)
{
	return Stage == MIR::Stage_Vertex ? TEXT("__Material_UB_VS__") : TEXT("__Material_UB__");
}

#endif // #if WITH_EDITOR
