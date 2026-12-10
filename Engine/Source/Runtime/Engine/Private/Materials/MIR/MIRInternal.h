// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "Materials/MIR/MIRCommon.h"
#include "Materials/MaterialParameters.h"
#include "MaterialShared.h"

#if WITH_EDITOR

namespace MIR {

// Tracks a subgraph scope opened by a UMaterialExpression. Chains form via Parent up to the root
// (which carries a null SubgraphExpression). The (SubgraphExpression, Parent) pair uniquely
// identifies every instantiation, including nested and duplicate subgraphs. The Outputs[] flexible
// array at the tail is populated by Create() in one allocation.
struct FSubgraphContext
{
	// The expression that declared this subgraph scope (null for root).
	UMaterialExpression* SubgraphExpression{};

	// Parent scope from which this subgraph was instantiated (null for root).
	FSubgraphContext* Parent{};

	// User-friendly label for this scope (e.g. the called function asset's name). Used by error
	// reporting to print a readable callstack. NAME_None on the root scope.
	FName Name;

	// Number of inputs.
	int32 NumInputs;

	// One bit per input, tracks which parent-side connection insights have already been pushed.
	uint64* InputInsightsBitField;

	// Length of Outputs[].
	int32 NumOutputs;

	// Parameter owner scope for this subgraph (layer/blend disambiguation for parameter expressions).
	FMaterialParameterInfo ParameterOwner;

	// The expressions and their output indices generating this subgraph's outputs.
	FSubgraphOutputMapping Outputs[];

	// Allocates a context into the given allocator.
	static FSubgraphContext* Create(FMemStackBase& Allocator, UMaterialExpression* InSubgraphExpression, FName InName, FSubgraphContext* InParent, int32 NumInputs, TConstArrayView<FSubgraphOutputMapping> Outputs, FMaterialParameterInfo const& InParameterOwner = FMaterialParameterInfo{});
};

} // namespace MIR

namespace MIR::Internal {

// Resolves the value for a given expression input, following through call scope boundaries.
// Returns an empty TOptional if a dependency was pushed (caller should defer).
// Returns TOptional with the value (possibly nullptr for disconnected inputs) when available.
TOptional<FValue*> RequestInputValue(FModuleBuilderImpl* Builder, const FExpressionInput* Input);

// Flows a value into a given expression output.
void BindValueToExpressionOutput(FModuleBuilderImpl* Builder, const FExpressionOutput* Output, FValue* Value);

// Registers the source value that a given expression output was pre-masked from.
void BindPreMaskValueToExpressionOutput(FModuleBuilderImpl* Builder, const FExpressionOutput* Output, FValue* Value);

// Registers the current expression as a subgraph with its own scope.
// Name is the user-friendly label for the scope (e.g. the called function name) printed in error callstacks.
// NumInputs is the number of input expressions in this subgraph.
// Outputs[i] is the inner expression that produces output i.
void DeclareSubgraph(FModuleBuilderImpl* Builder, FName Name, int32 NumInputs, TConstArrayView<FSubgraphOutputMapping> Outputs);

// DeclareSubgraph overload that also sets the layer/blend parameter owner scope for parameter disambiguation.
void DeclareSubgraph(FModuleBuilderImpl* Builder, FName Name, int32 NumInputs, TConstArrayView<FSubgraphOutputMapping> Outputs, FMaterialParameterInfo const& ParameterOwner);

// Returns the parameter owner of the nearest enclosing subgraph with a non-global association,
// or a default GlobalParameter FMaterialParameterInfo if no layer/blend scope is active.
FMaterialParameterInfo GetCurrentParameterOwner(FModuleBuilderImpl* Builder);

// Fetches the value from the subgraph expression's input pin at the given index, resolving in the parent scope.
// Returns an empty TOptional if a dependency was pushed (caller should defer).
// Returns nullptr if not inside a subgraph scope or if the index is invalid.
TOptional<FValue*> RequestSubgraphInputValue(FModuleBuilderImpl* Builder, int32 InputIndex);

// Returns the expression that declared the current subgraph scope, or null if at root level.
UMaterialExpression* GetSubgraphExpression(FModuleBuilderImpl* Builder);

// Returns the subgraph scope the builder is currently emitting into.
const FSubgraphContext* GetCurrentSubgraph(const FModuleBuilderImpl* Builder);

// Applies a parameter override from the active subgraph chain to InOutMeta, if any enclosing
// UMaterialExpressionMaterialFunctionCall's MaterialFunction overrides the given parameter.
void ApplySubgraphParameterOverride(FModuleBuilderImpl* Builder, FName ParameterName, FMaterialParameterMetadata& InOutMeta);

// Unified error reporter helper. Pushes the formatted error to the given Module.
void ReportError(FModule* Module, UMaterialExpression* Expression, const FSubgraphContext* Subgraph, FString Message);

} // namespace MIR::Internal

#endif // #if WITH_EDITOR
