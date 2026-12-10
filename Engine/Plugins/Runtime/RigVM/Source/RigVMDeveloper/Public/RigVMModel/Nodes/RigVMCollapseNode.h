// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "RigVMModel/Nodes/RigVMLibraryNode.h"
#include "RigVMModel/RigVMGraph.h"
#include "RigVMCollapseNode.generated.h"

#define UE_API RIGVMDEVELOPER_API

/**
 * The Collapse Node is a library node which stores the 
 * function and its nodes directly within the node itself.
 */
UCLASS(MinimalAPI, BlueprintType)
class URigVMCollapseNode : public URigVMLibraryNode
{
	GENERATED_BODY()

public:

	UE_API URigVMCollapseNode();

	// RigVM node interface
	UE_API virtual FText GetToolTipText() const override;

	// Library node interface
	virtual FString GetNodeCategory() const override { return NodeCategory; }
	virtual FString GetNodeKeywords() const override { return NodeKeywords; }
	virtual FString GetNodeDescription() const override { return NodeDescription; }
	UE_API virtual URigVMFunctionLibrary* GetLibrary() const override;
	// True iff this is a function definition (outer graph is a URigVMFunctionLibrary), as opposed to a
	// plain subgraph organiser. Gates FunctionGuid ownership and the IsPure / GetExternalVariables paths.
	bool IsGraphFunctionDefinition() const { return GetLibrary() != nullptr;}
	virtual URigVMGraph* GetContainedGraph() const override { return ContainedGraph; }
	UE_API virtual TArray<FRigVMExternalVariable> GetExternalVariables() const override;
	UE_API virtual bool IsPure() const override;

	// Stamps this node's owned FunctionGuid onto the identity slot of the base identifier.
	UE_API virtual FRigVMGraphFunctionIdentifier GetFunctionIdentifier() const override;

	// Per-argument identity Guid for an exposed pin (from PinNameToGuid), stamped into the header
	// by GetFunctionHeader so it travels out to reference nodes.
	UE_API virtual FGuid GetArgumentGuidForPin(const URigVMPin* InPin) const override;

	// Raw persisted FunctionGuid, with no deterministic fallback (unlike GetFunctionIdentifier()).
	const FGuid& GetFunctionGuid() const { return FunctionGuid; }

	// PostLoad upgrade for function definitions saved before FunctionGuid existed; assigns a
	// deterministic Guid. No-ops for already-stamped and non-function nodes, so safe to call blanket.
	UE_API void BootstrapFunctionGuidIfNeeded();

	// Asset-duplication re-GUID: fresh FunctionGuid and per-argument Guids so the copy is a distinct function,
	// reporting old->new so the caller re-aims internal references. Gated on IsGraphFunctionDefinition().
	// A non-empty seed derives the new Guids from it instead of randomly, so load-time fixups stay deterministic.
	UE_API void ReGuidAsDuplicatedFunction(TMap<FGuid, FGuid>& OutFunctionGuidOldToNew, TMap<FGuid, FGuid>& OutArgumentGuidOldToNew, const FString& InDeterministicSeed = FString());

	UE_API FString GetEditorSubGraphName() const;

	UE_API FGuid FindPinGuid(const URigVMPin* InPin) const;
private:

	UPROPERTY()
	TObjectPtr<URigVMGraph> ContainedGraph;

	// Stable per-function identity Guid; invalid on non-function nodes. Stamped by AddFunctionToLibrary,
	// older assets upgraded in PostLoad via BootstrapFunctionGuidIfNeeded(). VisibleAnywhere for the Details panel.
	UPROPERTY(VisibleAnywhere, Category=Function)
	FGuid FunctionGuid;

	UPROPERTY()
	FString NodeCategory;

	UPROPERTY()
	FString NodeKeywords;

	UPROPERTY()
	FString NodeDescription;
	
	// Per-exposed-pin argument identity. Mutated only when the exposed-pin set changes (add mints, remove
	// drops, rename re-keys preserving the Guid), by the load-time backfill, and by duplication re-GUID.
	UPROPERTY()
	TMap<FName, FGuid> PinNameToGuid;

	friend class URigVMController;
	friend class FRigVMMinimalEnvironment;
};

#undef UE_API
