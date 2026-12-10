// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "GraphDsl/DslForm.h"

class UAnimStateConduitNode;
class UAnimStateTransitionNode;

/**
 * Transition and conduit rules. A rule graph is a pure data graph that ends in the transition result node, and it is
 * spelled by the Blueprint dialect's expression grammar: (rule bind... expression), where each bind is a
 * (bind Name expression) form for a shared sub-expression and the last form feeds the result node.
 */
namespace UE::GraphDsl::AnimBlueprintDsl
{
	class FDiagnostics;

	/** Spells a rule graph as a (rule ...) form. A rule the dialect cannot spell reads as (rule (opaque Kind "reason")).
	 *  The kind is bound for a rule bound to a property or function, or unspellable for a rule graph the Blueprint
	 *  dialect cannot read. Shared, custom blend and automatic rules read normally. */
	void RaiseRule(UAnimStateTransitionNode& Transition, FDslForm& OutRule);
	void RaiseRule(UAnimStateConduitNode& Conduit, FDslForm& OutRule);

	/** Replaces a rule with a (rule ...) form. An (opaque ...) marker leaves the rule as it is, and has to match what
	 *  Raise gives now. A rule that is opaque now is never overwritten by an expression. A rule the text leaves as it
	 *  is keeps its nodes. */
	[[nodiscard]] bool LowerRule(UAnimStateTransitionNode& Transition, const FDslForm& RuleForm, FDiagnostics& Diagnostics, const FString& Context);
	[[nodiscard]] bool LowerRule(UAnimStateConduitNode& Conduit, const FDslForm& RuleForm, FDiagnostics& Diagnostics, const FString& Context);
}
