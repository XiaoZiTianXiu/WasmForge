// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Graph/RigUnit_AnimNextBase.h"
#include "AnimNextExecuteContext.h"
#include "RigUnit_AnimNextGraphEvaluator.generated.h"

#define UE_API UAFANIMGRAPH_API

struct FAnimNextGraphEvaluatorExecuteDefinition;
struct FRigVMRegistry_NoLock;

/**
 * Animation graph evaluator
 * This node is only used at runtime.
 * It performs the animation graph update and evaluation through the data provided in the execution context.
 * It also holds all latent/lazy pins that the graph references in the editor.
 */
USTRUCT(meta=(Hidden, DisplayName="Animation Runtime Output", Category="Events", NodeColor="1, 0, 0"))
struct FRigUnit_AnimNextGraphEvaluator : public FRigUnit_AnimNextBase
{
	GENERATED_BODY()

	// The execute context used for the execution flow
	UPROPERTY(meta = (Input, Output))
	FAnimNextExecuteContext ExecuteContext;

	static UE_API void StaticExecute(FRigVMExtendedExecuteContext& RigVMExecuteContext, FRigVMMemoryHandleArray RigVMMemoryHandles, FRigVMPredicateBranchArray RigVMBranches);

	// The graph evaluator entry point is dynamically registered because it can have any number of latent pins with their own name/type
	// RigVM requires a mapping between argument list and method name and so we register things manually
	static UE_API void RegisterExecuteMethod(const FAnimNextGraphEvaluatorExecuteDefinition& ExecuteDefinition);

	// Makes sure InRegistry has a valid entry for the execute method, registering it if missing and repairing entries with a null function pointer.
	// Used for a VM's localized registry, which may reference the dynamically registered method without a function pointer after loading cooked data.
	static UE_API void EnsureExecuteMethodInRegistry(const FAnimNextGraphEvaluatorExecuteDefinition& ExecuteDefinition, FRigVMRegistry_NoLock& InRegistry);

	// Returns an existing execute method, if found. Otherwise, nullptr is returned.
	static UE_API const FAnimNextGraphEvaluatorExecuteDefinition* FindExecuteMethod(uint32 ExecuteMethodHash);
};

#undef UE_API
