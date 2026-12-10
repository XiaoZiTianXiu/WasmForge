// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "Materials/MIR/MIRCommon.h"
#include "Materials/MaterialInsights.h"

#if WITH_EDITOR

namespace MIR
{

// Translator-internal helper that gathers editor-facing metadata while MIR is being built.
// The metadata feeds the material editor's debugging and UI surfaces: things like accurate
// per-edge type information for semantic wire coloring, the origin expression and subgraph
// context behind each emitted value (used to display semantic info on expressions and to
// trace values back through nested function calls), and so on.
//
// The design is event-driven: the translator calls OnXXX hooks as semantic events occur
// (a subgraph scope is opened, translation enters an expression, a value is emitted, an
// edge is connected) and this builder records them into the target FMaterialInsights,
// interning and deduplicating along the way. This keeps editor-only bookkeeping out of
// the hot translation paths.
struct FMetadataBuilder
{
	// Connects this instance to the target insights. Passing nullptr disables recording.
	void Setup(FMaterialInsights* InInsights);

	// Whether recording is active.
	bool IsActive() const { return Insights != nullptr; }

	// Access to the connected insights, or nullptr when recording is disabled.
	FMaterialInsights* GetInsights() const { return Insights; }

	// A new subgraph scope has been created. Context identifies the scope for later
	// OnEnteredExpression calls. A null SubgraphExpression creates a transparent scope.
	void OnSubgraphContextCreated(const FSubgraphContext* Context, const FSubgraphContext* ParentContext, const UMaterialExpression* SubgraphExpression);

	// Translation has entered a new scope. Subsequent OnValueEmitted calls attribute to
	// this (OriginExpression, Context) pair until the next OnEnteredExpression. A null
	// OriginExpression denotes values synthesized by the translator itself.
	void OnEnteredExpression(UMaterialExpression* OriginExpression, const FSubgraphContext* Context);

	// A new MIR value was emitted in the current scope. SourceExpression is the expression that
	// emitted the value, captured into the value-to-source map on first emission alongside the
	// subgraph scope last seen by OnEnteredExpression.
	void OnValueEmitted(const MIR::FValue* NewValue, UMaterialExpression* SourceExpression);

	// An expression-input edge should be recorded in the connection insights.
	void OnConnection(const UObject* InputObject, int32 InputIndex, const UMaterialExpression* OutputExpression, int32 OutputIndex, const MIR::FValue* OutputValue);

	// Walks the recorded connection insights and sets bIsHalf from the producing values' Analysis_Half flags.
	void FinalizeConnectionInsightPrecision();

	// Records the expression that first emitted a value alongside the subgraph scope active at the
	// time. Both are surfaced during analysis to attribute errors and to print a subgraph callstack.
	struct FValueSource
	{
		UMaterialExpression* Expression{};
		const FSubgraphContext* Subgraph{};
	};

	// Returns the source recorded on first emission of Value: the expression that emitted it and the
	// subgraph scope active at the time. Either field may be null if unknown.
	FValueSource FindValueSource(const MIR::FValue* Value) const;

	/* Internal */

	struct FValueOriginInsightKeyFuncs : DefaultKeyFuncs<const FMaterialInsights::FValueOriginInsight*>
	{
		static bool Matches(KeyInitType A, KeyInitType B);
		static uint32 GetKeyHash(KeyInitType Key);
	};

	struct FValueContextInsightKeyFuncs : DefaultKeyFuncs<const FMaterialInsights::FValueContextInsight*>
	{
		static bool Matches(KeyInitType A, KeyInitType B);
		static uint32 GetKeyHash(KeyInitType Key);
	};

	FMaterialInsights* Insights{};

	// Resolves subgraph contexts to their interned insight node.
	TMap<const FSubgraphContext*, const FMaterialInsights::FValueContextInsight*> ContextKeyToInsight;

	// Content-keyed dedup for nodes allocated in the insights allocator.
	TSet<const FMaterialInsights::FValueOriginInsight*, FValueOriginInsightKeyFuncs> ValueOriginInsightSet;
	TSet<const FMaterialInsights::FValueContextInsight*, FValueContextInsightKeyFuncs> ValueContextInsightSet;

	// Origin attributed to emissions since the last OnEnteredExpression.
	const FMaterialInsights::FValueOriginInsight* CurrentOrigin{};

	// Subgraph scope last announced by OnEnteredExpression, copied into FValueSource for new emissions.
	const FSubgraphContext* CurrentSubgraph{};

	// Maps each value to its first-emission source. Populated by the emitter on first emission, then
	// queried during analysis to attribute errors and trace the subgraph chain back to root.
	TMap<const MIR::FValue*, FValueSource> ValueToSource;

	// Parallel to Insights->ConnectionInsights: the producing MIR value for each insight, captured
	// during OnConnection.  Read by FinalizeConnectionInsightPrecision after the analyzer's forward
	// and backward precision passes have resolved Analysis_Half.  Cleared after finalization.
	TArray<const MIR::FValue*> ConnectionInsightOutputValues;
};

} // namespace MIR

#endif // WITH_EDITOR
