// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "RigVMCore/RigVMGraphFunctionDefinition.h"
#include "RigVMModel/RigVMGraph.h"
#include "RigVMModel/Nodes/RigVMLibraryNode.h"
#include "RigVMFunctionReferenceNode.generated.h"

#define UE_API RIGVMDEVELOPER_API

class URigVMFunctionLibrary;

/**
 * The Function Reference Node is a library node which references
 * a library node from a separate function library graph.
 */
UCLASS(MinimalAPI, BlueprintType)
class URigVMFunctionReferenceNode : public URigVMLibraryNode
{
	GENERATED_BODY()

public:

	// URigVMNode interface
	UE_API virtual FString GetNodeTitle() const override;
	UE_API virtual FLinearColor GetNodeColor() const override;
	UE_API virtual FText GetToolTipText() const override;
	UE_API virtual FName GetDisplayNameForPin(const URigVMPin* InPin) const override;
	UE_API virtual FString GetCategoryForPin(const FString& InPinPath) const override;
	UE_API virtual int32 GetIndexInCategoryForPin(const FString& InPinPath) const override;
	UE_API virtual FText GetToolTipTextForPin(const URigVMPin* InPin) const override;
	UE_API virtual TArray<FString> GetPinCategories() const override;
	UE_API virtual FRigVMNodeLayout GetNodeLayout(bool bIncludeEmptyCategories) const override;
	// end URigVMNode interface

	// URigVMLibraryNode interface
	UE_API virtual FString GetNodeCategory() const override;
	UE_API virtual FString GetNodeKeywords() const override;
	UE_API virtual TArray<FRigVMExternalVariable> GetExternalVariables() const override;
	virtual const FRigVMTemplate* GetTemplate() const override { return nullptr; }
	UE_API virtual FRigVMGraphFunctionIdentifier GetFunctionIdentifier() const override;
	// end URigVMLibraryNode interface

	UE_API bool IsReferencedFunctionHostLoaded() const;
	UE_API bool IsReferencedNodeLoaded() const;
	UE_API URigVMLibraryNode* LoadReferencedNode() const;

	// Variable remapping
	UE_API bool ReferencesFunctionInSamePackage() const;
	UE_API bool RequiresVariableRemapping() const;
	UE_API bool IsFullyRemapped() const;
	UE_API const TMap<FName, FName> GetVariableMap() const;
	UE_API FName GetOuterVariableName(const FName& InInnerVariableName) const;
	UE_API FString GetOuterVariablePath(const FName& InInnerVariableName) const;
	// end Variable remapping

	UE_API virtual uint32 GetStructureHash() const override;

	UFUNCTION(BlueprintCallable, Category = RigVMLibraryNode, meta = (DisplayName = "GetReferencedFunctionHeader", ScriptName = "GetReferencedFunctionHeader"))
	FRigVMGraphFunctionHeader GetReferencedFunctionHeader_ForBlueprint() const { return GetReferencedFunctionHeader(); }

	const FRigVMGraphFunctionHeader& GetReferencedFunctionHeader() const { return ReferencedFunctionHeader; }

	UE_API void UpdateFunctionHeaderFromHost();

	// Re-aims an in-duplicate reference at the re-GUID'd function identity so the copy is self-contained
	// (see URigVMCollapseNode::ReGuidAsDuplicatedFunction). The caller passes a new Guid only for in-duplicate
	// targets, so references into other assets keep their identity. Rewrites LibraryPointer and both Guid stores.
	UE_API void RewriteReferencedFunctionGuid(const FGuid& NewFunctionGuid, const TMap<FGuid, FGuid>& InArgumentGuidOldToNew);

	UE_API const FRigVMGraphFunctionData* GetReferencedFunctionData(bool bLoadIfNecessary = true) const;
	UE_API bool SupportsCallable() const;

	// Captured argument Guid for a pin, from PinNameToGuid. Invalid when the pin has no captured Guid.
	UE_API FGuid FindPinGuid(const URigVMPin* InPin) const;

	// Resolves a pin to its argument in the referenced header. Guid-primary so the match survives an
	// upstream rename; a Guid no longer in the header resolves to nullptr rather than rebinding to a
	// same-named different-identity argument. Falls back to name matching only for pins with no Guid.
	UE_API const FRigVMGraphFunctionArgument* FindArgumentForPin(const URigVMPin* InPin) const;

	UE_API TArray<FRigVMTag> GetVariantTags() const;

	UE_API FRigVMReferenceNodeData GetReferenceNodeData() const;

protected:

	UE_API virtual FString GetOriginalDefaultValueForRootPin(const URigVMPin* InRootPin) const override;
	UE_API TArray<FRigVMExternalVariable> GetAssetExternalVariables() const;
	
private:

	UE_API virtual TArray<int32> GetInstructionsForVMImpl(const FRigVMExtendedExecuteContext& Context, URigVM* InVM, const FRigVMASTProxy& InProxy = FRigVMASTProxy()) const override;
	UE_API const URigVMPin* FindReferencedPin(const URigVMPin* InPin) const;
	UE_API const URigVMPin* FindReferencedPin(const FString& InPinPath) const;

	// Rebuilds PinNameToGuid from the current header's arguments; returns true if any Guid was captured.
	// Renamed-away names bridge via the caller's previous-pin snapshot (see GenerateRepopulatePinsNodeData).
	UE_API bool CaptureArgumentGuidsFromHeader();

	// Heals a reference whose Guid resolves to a different function than the one it names, which happens when the
	// host once held several functions sharing one Guid. Re-aims it at the host function with the stored name,
	// provided that function has the same argument names. Returns true if the reference was rewritten.
	UE_API bool RealignToNamedFunctionIfAliased();

	// Per-pin argument Guids keyed by name. Mutated only at pin-set boundaries: rebuilt whenever this node's
	// pins are repopulated (load refresh and interface edits), seeded on load for pre-GuidForFunctions assets,
	// and Guid-translated by duplication re-GUID. Never touched by compile or save.
	UPROPERTY()
	TMap<FName, FGuid> PinNameToGuid;

	//void SetReferencedFunctionData(FRigVMGraphFunctionData* Data);

	UPROPERTY(AssetRegistrySearchable)
	FRigVMGraphFunctionHeader ReferencedFunctionHeader;
	
	UPROPERTY(AssetRegistrySearchable, meta=(DeprecatedProperty=5.2))
	TSoftObjectPtr<URigVMLibraryNode> ReferencedNodePtr_DEPRECATED;

	UPROPERTY()
	TMap<FName, FName> VariableMap_DEPRECATED;

	friend class URigVMController;
	friend class FRigVMParserAST;
	friend class URigVMBlueprint;
	friend class IRigVMClientHost;
	friend class IRigVMEditorAssetInterface;
	friend struct FRigVMClient;
	friend struct EngineTestRigVMFramework;
	friend class FRigVMExampleAssetActions;
	friend class FControlRigAssetActions;
};

#undef UE_API
