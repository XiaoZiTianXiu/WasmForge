// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "Containers/UnrealString.h"
#include "GraphDsl/DslForm.h"
#include "GraphDsl/GraphDslError.h"
#include "Templates/Function.h"

class UEdGraph;
class UEdGraphNode;

namespace UE::GraphDsl::BlueprintDsl
{
	/**
	 * A data input pin that a pure expression feeds.
	 * The node must have no execution pins.
	 * The Blueprint dialect does not read the node itself, as with an Animation Blueprint transition result or an anim node whose property is exposed as a pin.
	 * RaiseExpressionInputs and LowerExpressionInputs refuse an input outright when it names no node, a node outside Graph, a node with execution pins, or a pin the node does not have.
	 * They refuse a parameter the same way when it names no node, a node outside Graph, a node without that output pin, or a reroute.
	 * They also refuse a parameter name that is empty, starts with a colon, is _, self, null, true or false, or is used by another parameter.
	 * LowerExpressionInputs also refuses a pin that it lists twice.
	 */
	struct FBlueprintDslExpressionInput
	{
		UEdGraphNode* Node = nullptr;
		FString PinName;

		/**
		 * The expression that feeds the pin.
		 * RaiseExpressionInputs fills it in, and LowerExpressionInputs wires it.
		 */
		FDslForm Expression;

		/**
		 * LowerExpressionInputs only clears the pin when this is false.
		 * RaiseExpressionInputs sets it to true on a spelled input.
		 */
		bool bHasExpression = true;

		/**
		 * True when RaiseExpressionInputs spelled the pin, and then Expression holds the spelling.
		 * Check it before lowering a raised input, because LowerExpressionInputs does not read it and an unspelled input holds an empty Expression.
		 */
		bool bSpelled = false;

		/**
		 * Why RaiseExpressionInputs could not spell the pin.
		 * A pin that spells alone but not together with the others holds the error of the combined attempt.
		 */
		FGraphDslError Error;

		/**
		 * Optional, for LowerExpressionInputs.
		 * It runs before the write changes this pin, so the caller can take state of the pin that a new value overrides, such as a property binding.
		 * It returns a function that puts that state back, and the write calls that function when it rolls back.
		 * The write does not call it after the write succeeds.
		 */
		TFunction<TFunction<void()>()> ClaimPin;
	};

	/**
	 * A data output pin that expressions read by a name.
	 * The Blueprint dialect does not read the node itself, as with the parameter pin of an Animation Blueprint layer's input pose node.
	 * Expressions read the pin the way they read a function's parameters.
	 * The node must not be a reroute, which reads as the node behind it.
	 */
	struct FBlueprintDslExpressionParameter
	{
		UEdGraphNode* Node = nullptr;
		FString PinName;

		/**
		 * What the text calls the output.
		 * The text must not bind this name itself, and what happens when it does is not defined.
		 * It is not empty, does not start with a colon, is not _, self, null, true or false, and is not the name of another parameter.
		 */
		FString Name;
	};

	/**
	 * Spells the expression that feeds each of ExpressionInputs.
	 * It uses the expression grammar of the Blueprint dialect.
	 * A sub-expression read more than once goes to OutBinds as a (bind Name Expr) form, in dependency order, ahead of every expression.
	 * A link from an output in Parameters is spelled as its Name.
	 *
	 * Each input carries its own result.
	 * bSpelled is true and Expression holds the spelling, or bSpelled is false and Error says why the pin's tree cannot be spelled.
	 * Returns true when every input is spelled.
	 * Returns false when an input is not spelled, and then OutError holds the first failure.
	 * The spelled inputs stay valid, and OutBinds holds the shared binds of the inputs spelled together.
	 * Returns false with OutError set and no per-input result when the call is refused or the graph cannot be read.
	 * See FBlueprintDslExpressionInput for what is refused.
	 *
	 * The graph ends unchanged, but reading it may add and remove probe nodes for a moment.
	 */
	BLUEPRINTTOOLSETS_API bool RaiseExpressionInputs(UEdGraph& Graph, TArray<FBlueprintDslExpressionInput>& ExpressionInputs,
		TArray<FDslForm>& OutBinds, FGraphDslError& OutError, const TArray<FBlueprintDslExpressionParameter>& Parameters = TArray<FBlueprintDslExpressionParameter>());

	/**
	 * Writes the expressions that feed ExpressionInputs.
	 * The nodes that own the pins stay.
	 * The old pure nodes that fed the pins are deleted when nothing else reads them.
	 * The new nodes are laid out to the left of the node they feed.
	 * The graph then matches the text, not the old nodes.
	 * Comments and node identity of the replaced nodes are not kept, and a new node of the same class and title takes the position of a replaced one.
	 * An input with bHasExpression false is only cleared, and an input left out of the call is not touched.
	 * Binds holds (bind Name Expr) forms, and the expressions hold no statements.
	 * A Binds entry that is not a (bind ...) form, and any form that holds a (stale ...) form, is refused.
	 * A name in Parameters wires to its output pin.
	 * The caller owns the undo transaction and the compile.
	 * State of a pin besides its links and default, such as a property binding, belongs to the caller.
	 * ClaimPin of an input takes that state before the write changes the pin, and the function it returns puts the state back when the write is rolled back.
	 *
	 * Returns true when every input was lowered.
	 * Returns false with OutError set when the text cannot be wired or the call is refused.
	 * See FBlueprintDslExpressionInput for what is refused.
	 * A refusal changes nothing.
	 * A failed write puts the graph back as it was, except that an operator the engine retyped and a pin the engine split stay changed.
	 * A new node that cannot be deleted stays, and a warning says so.
	 * A node that rebuilds its pins when a link changes its layout can lose links on pins that are not inputs of the call, and a rollback does not restore them.
	 * The write connects data pins only, through the base Blueprint schema, so it does not apply the pose rules of an animation graph.
	 * OutWarnings holds problems that did not stop the call, and the call appends to it.
	 */
	BLUEPRINTTOOLSETS_API bool LowerExpressionInputs(UEdGraph& Graph, const TArray<FBlueprintDslExpressionInput>& ExpressionInputs,
		const TArray<FDslForm>& Binds, TArray<FString>& OutWarnings, FGraphDslError& OutError,
		const TArray<FBlueprintDslExpressionParameter>& Parameters = TArray<FBlueprintDslExpressionParameter>());

	/**
	 * The spelling of the pure expression that feeds one expression input pin.
	 * Binds holds the shared sub-expressions as (bind Name Expr) forms, and Final is the expression that feeds the pin.
	 * An Animation Blueprint transition rule is such a body: its result node holds the input pin.
	 */
	struct FBlueprintDslExpressionBody
	{
		TArray<FDslForm> Binds;
		FDslForm Final;
	};

	/** Raises one pin. See RaiseExpressionInputs for the return value, the failure behaviour and Parameters. */
	BLUEPRINTTOOLSETS_API bool RaiseExpressionInput(UEdGraph& Graph, UEdGraphNode& InputNode, const FString& PinName, FBlueprintDslExpressionBody& OutExpression,
		FGraphDslError& OutError, const TArray<FBlueprintDslExpressionParameter>& Parameters = TArray<FBlueprintDslExpressionParameter>());

	/** Lowers one pin. See LowerExpressionInputs for the return value, the failure behaviour and Parameters. */
	BLUEPRINTTOOLSETS_API bool LowerExpressionInput(UEdGraph& Graph, UEdGraphNode& InputNode, const FString& PinName, const FBlueprintDslExpressionBody& Expression,
		TArray<FString>& OutWarnings, FGraphDslError& OutError, const TArray<FBlueprintDslExpressionParameter>& Parameters = TArray<FBlueprintDslExpressionParameter>());

	/**
	 * Returns whether Form is a call or an operator that LowerExpressionInputs turns into nodes.
	 * A symbol, a literal, an array, a tuple and a (struct ...) value are not.
	 */
	BLUEPRINTTOOLSETS_API bool IsExpressionForm(const FDslForm& Form);
}
