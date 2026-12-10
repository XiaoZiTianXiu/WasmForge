// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "AnimBlueprintDslShared.h"
#include "GraphDsl/DslForm.h"

class UEdGraph;

/**
 * AnimGraphs: the AnimGraph and the graph inside each state. Nodes are binds, pose links are keyword
 * values naming the bind that feeds them, and settings are :`Property` values of the node's anim node.
 *
 *   (bind Walk (`SequencePlayer` :`Sequence` "/Game/Anim/A_Walk.A_Walk" :`PlayRate` 1.2))
 *   (bind Output (`Root` :`Result` Walk))
 */
namespace UE::GraphDsl::AnimBlueprintDsl
{
	/** Spells every node of an AnimGraph as a bind, producers before consumers, in a stable order.
	 *  Reports each node, connection or value the dialect cannot spell. */
	void RaiseAnimGraph(UEdGraph* Graph, TArray<FDslForm>& OutBinds, FDiagnostics& Diagnostics);

	/** Makes an AnimGraph match the binds: nodes are reused by name and class, created, or removed, and
	 *  every pose link is rebuilt. Root, state result, linked input pose and blend stack input nodes are never removed. */
	[[nodiscard]] bool LowerAnimGraph(UEdGraph* Graph, const TArray<const FDslForm*>& BindForms, FDiagnostics& Diagnostics);
}
