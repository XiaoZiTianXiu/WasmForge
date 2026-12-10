// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#if WITH_EDITOR

#include "Containers/ContainersFwd.h"  // TArray, FString
#include "RHIFeatureLevel.h"           // ERHIFeatureLevel
#include "RHIShaderPlatform.h"         // EShaderPlatform
#include "SceneTypes.h"                // EMaterialQualityLevel, TRefCountPtr
#include "UObject/ObjectPtr.h"         // TObjectPtr

class FMaterial;
class ITargetPlatform;
class UMaterialExpression;
class FMaterialCompilationOutput;
struct FMaterialInsights;
class FMaterialShaderMapId;
class FShaderKeyGenerator;
struct FSharedShaderCompilerEnvironment;
struct FStaticParameterSet;
namespace MIR { class FModule; }

// Parameters for translating a material graph to MIR and/or HLSL.
struct FTranslateMaterialParams
{
	// The material being translated. Drives platform, blend mode, preview state, and profile.
	FMaterial* Material = nullptr;

	const ITargetPlatform* TargetPlatform = nullptr;
	ERHIFeatureLevel::Type FeatureLevel = ERHIFeatureLevel::Num;
	EMaterialQualityLevel::Type QualityLevel = EMaterialQualityLevel::Num;
	const FStaticParameterSet* StaticParameters = nullptr;

	// Preview expression when translating a material graph node preview; null otherwise.
	UMaterialExpression* PreviewExpression = nullptr;

	// Output pin index on PreviewExpression to source the preview value from. Unused when PreviewExpression is null.
	int32 PreviewOutputIndex = 0;

	// Required by TranslateMaterialToHLSL for path dispatch and the legacy translator.
	const FMaterialShaderMapId* ShaderMapId = nullptr;

	// Receives MIR and HLSL translation diagnostics; null means insights are not collected.
	FMaterialInsights* TargetInsights = nullptr;

	// Optional; if non-null, populated with error strings and offending expressions on failure.
	TArray<FString>* OutCompileErrors = nullptr;
	TArray<TObjectPtr<UMaterialExpression>>* OutErrorExpressions = nullptr;
};

// Builds the MIR module for the given material. Returns true on success.
// On failure, any non-null Out* arrays in Params are populated with error details,
// and OutModule contains the errors accessible via GetErrors().
bool TranslateMaterialToMIR(const FTranslateMaterialParams& Params, MIR::FModule& OutModule, FMaterialCompilationOutput& OutCompilationOutput);

// Builds HLSL for the given material, using either the MIR or legacy path based on
// Params.ShaderMapId->bUsingNewHLSLGenerator. Returns true on success.
// Populates OutCompilationOutput and OutMaterialEnvironment (including the generated Material.ush).
bool TranslateMaterialToHLSL(const FTranslateMaterialParams& Params, FMaterialCompilationOutput& OutCompilationOutput, TRefCountPtr<FSharedShaderCompilerEnvironment>& OutMaterialEnvironment);

// Appends the material IR translation version to the shader key generation so that changing the MIR version triggerrs
// shader recompilation. Platform adds the versions of platform-specific translation (the web shader platforms' mip bias, and the
// distance-field fallback where UsesWebDistanceFieldFallback holds: the web platforms without distance fields and the editor's
// previews of them).
void AppendMaterialIRTranslationVersion(FShaderKeyGenerator& KeyGen, EShaderPlatform Platform);

#endif // WITH_EDITOR
