// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#if WITH_EDITOR

#include "Materials/MIR/MIRModule.h"
#include "Materials/MIR/MIRDebug.h"
#include "Materials/MIR/MIRValues.h"
#include "Materials/MIR/MIRTypes.h"
#include "Materials/MIR/MIRInternal.h"
#include "Materials/MaterialInsights.h"
#include "Materials/MIR/MIRPreshader.h"
#include "MaterialShared.h"
#include "Engine/Texture.h"

namespace MIR {

// It analyzes a value or instruction, performing semantic validation and side-effects execution.
//
// These analyze functions allow a value or instruction to perform non-trivial custom operations
// and validation. These operations may have side effects, such as setting state in
// CompilationOutput, allocating resources, etc. The reason these are done here (rather than at
// FValue emission time) is that only values which are *actually* used (not pruned as unused or
// optimized out) are analyzed. In other words, while implementing a value's analyze function, you
// are guaranteed that the value is needed in the final material.
//
// Only values that require this kind of post-emission validation or that generate sidecar
// resources should define Analyze functions. Otherwise, they can omit them.

// There are two types of analyze functions: Analyze() and AnalyzeInStage().
// - Analyze() is invoked once, regardless of which stage (vertex, pixel, or both) the value is
//   scheduled for. It runs before any per-stage logic.
// - Some values require all or part of their analysis logic to run per stage. These should
//   implement AnalyzeInStage() with that stage-specific logic.
//
// IMPORTANT: Only give a value AnalyzeInStage() if it needs per-stage analysis. If the logic is
// stage-agnostic, it belongs in Analyze(). A value can implement both Analyze() and
// AnalyzeInStage() if it needs general logic once and other logic per stage.
//
// # GraphProperties
// Analyze functions can set and read GraphProperty flags. These are per-(value, entry-point) bitflags that are
// automatically propagated as the IR graph is analyzed. When a value receives its Analyze() call,
// all its dependencies have already been analyzed, so it can freely inspect their GraphProperties
// for the current entry point. For example, it can verify that no other value sets a specific graph
// property upstream.
struct FValueAnalyzer
{
	// Performs stage-agnostic analysis on the given value.
	void Analyze(MIR::FValue* Value);

	// Performs stage-specific analysis on the given value, if the value kind requires some.
	void AnalyzeInStage(MIR::FValue* Value, MIR::EStage Stage);

	// Module-wide backward precision propagation pass. Walks the IR in reverse order from entry-point outputs
	// and lets each consumer's resolved precision pull its operands' precision in the same direction: a Half
	// consumer demotes still-unconstrained operands to Half, a Full consumer promotes them.  Acts as a no-op
	// on values with explicit user precision markup, Time-dependent values (forced Full), "leaf" kinds whose
	// precision is implicitly determined, and uniform expressions.  Currently gated by CVar
	// r.Material.Translator.PrecisionBackwardProp for tech art evaluation purposes, with three modes -- disabled,
	// full only, and full plus half propagation.  TODO:  finalize on one mode, for consistency!
	void PerformBackwardPrecisionPropagation();

	// The material being built.
	UMaterialInterface* MaterialInterface{};
	
	// The destination module that will contain the result of material translation.
	MIR::FModule* Module{};

	// Owns the value-to-source-expression map used by analyze-time error reporting.
	MIR::FMetadataBuilder* MetadataBuilder{};

	// Reference to the UserData container in the Builder (same as FEmitter::UserData()).
	FUserData* BuilderUserData{};
	
	// Optional. Specifies the target MaterialInsights to populate, if provided.
	FMaterialInsights* Insights{};

	// Preshader intermediate representation
	FPreshaderEmitter* Preshader{};

	// True when the material's EMaterialFloatPrecisionMode is MFPM_Half_WithShaderParameters, which makes leaf
	// parameter values default to half precision unless overridden by explicit user markup.
	bool bDefaultParametersHalf{ false };

	// Entry point currently driving Analyze / AnalyzeInStage. INDEX_NONE outside an analyzer call.
	// Hooks read this to address per-entry-point linkage (graph properties, num users, blocks, ...).
	int32 CurrentEntryPointIndex{ INDEX_NONE };

	// Maps default values to their default-value offset, as used in UniformExpressionSet (e.g. UniformExpressionSet.AddDefaultParameterValue() and UniformExpressionSet.FindOrAddNumericParameter()).
	TMap<UE::Shader::FValue, uint32> UniformPrimitiveDefaultValueOffsets{};

	// Translator specific structure during generation of VT stacks. This is later converted to FMaterialVirtualTextureStack entries in FUniformExpressionSet.
	// The equivalent in the old translator is FHLSLMaterialTranslator::FMaterialVTStackEntry.
	struct FVTStackEntry
	{
		MIR::FValue* TexCoord{};
		bool bGenerateFeedback{};
		TextureAddress AddressU{ TA_MAX };
		TextureAddress AddressV{ TA_MAX };
		MIR::FValue* MipValue{};
		ETextureMipValueMode MipValueMode{ TMVM_None };
		bool bIsAdaptive{};
		float AspectRatio{ 1.0f };
		int32 PreallocatedStackTextureIndex{ INDEX_NONE };
		MIR::ETypeKind TypeKind{ MIR::ETypeKind::Poison };
		MIR::FValue* SourceTextureUniformIndirect{};
	};

	// VT stack entries during analysis. This is later converted to FMaterialVirtualTextureStack entries in FUniformExpressionSet.
	TArray<FVTStackEntry> VTStacks;

	// Per-kind running counters for texture collection type-prefix indices. Each counter is incremented as a new
	// collection uniform of that kind is registered, giving each collection its 0-based per-kind index without
	// scanning the UniformExpressionSet retrospectively.
	int32 NextVirtualCollectionTypePrefix{ 0 };
	int32 NextNonVirtualCollectionTypePrefix{ 0 };
};

// Exposed to allow module builder to initialize precision on output values that were never analyzed (folded operations optimized out of the graph).
void ResolveAnalysisPrecision(MIR::FValue* Value, bool bDefaultParametersHalf);

} // namespace MIR

#endif // #if WITH_EDITOR
