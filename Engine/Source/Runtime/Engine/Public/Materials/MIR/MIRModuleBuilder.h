// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "Engine/EngineTypes.h"
#include "RHIFeatureLevel.h"
#include "SceneTypes.h"
#include "Materials/MIR/MIRCommon.h"
#include "Materials/MIR/MIRUserData.h"
#include "Materials/MaterialTranslatorProfile.h"

#if WITH_EDITOR

namespace MIR {

struct FModuleBuildParams
{
	UMaterialInterface* MaterialInterface{};
	EShaderPlatform ShaderPlatform = EShaderPlatform::SP_NumPlatforms;
	const ITargetPlatform* TargetPlatform{};
	ERHIFeatureLevel::Type FeatureLevel = ERHIFeatureLevel::Num;
	EMaterialQualityLevel::Type QualityLevel = EMaterialQualityLevel::Num;
	EBlendMode BlendMode = EBlendMode::BLEND_MAX;
	const FStaticParameterSet* StaticParameters{};
	FMaterialInsights* TargetInsights{};
	UMaterialExpression* PreviewExpression{};
	int32 PreviewOutputIndex = 0;
	EMaterialTranslatorProfile Profile = EMaterialTranslatorProfile::Compatibility;
	bool bIsPreviewMaterial = false;
	bool bDefaultParametersHalf = false;
	
	// Custom output expressions to build into the module.
	TArray<UMaterialExpressionCustomOutput*> CustomOutputExpressions;
};

struct FModuleBuilder
{
	UE_NONCOPYABLE(FModuleBuilder);

	FModuleBuilder(const FModuleBuildParams& Params);
	~FModuleBuilder();
	
	// Build-scoped sidecar data accessible to expression Build() implementations during translation.
	FUserData& UserData();

	// @massimo.tristano Decompose this function and expose each individual stage
	// so that we can move more some material specific logic still living in the
	// builder outside of MIR to the frontend (the translator driver, currently FMaterial::Translate_New).
	bool Build(FModule* TargetModule);

	/*--------------------------------- Internal ---------------------------------*/

	// Backing allocator for the builder implementation and any build-scoped sidecar data.
	FMemStackBase Allocator;

	// Pointer to the private builder state; allocated at construction time.
	Internal::FModuleBuilderImpl* Impl{};
};

} // namespace MIR

#endif
