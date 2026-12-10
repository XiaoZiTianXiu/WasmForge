// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Entries/AnimNextRigVMAssetEntry.h"
#include "IAnimNextRigVMExportInterface.h"
#include "IAnimNextRigVMGraphInterface.h"
#include "Variables/UAFVariableScope.h"
#include "Kismet/BlueprintFunctionLibrary.h"
#include "AnimNextAnimationGraphEntry.generated.h"

class UUAFRigVMAssetEditorData;
class UAnimNextEdGraph;
enum class ERigVMGraphNotifType : uint8;

namespace UE::UAF::Editor
{
	struct FUtils;
	class FAnimNextAnimGraphEditorModule;
}

namespace UE::UAF::Tests
{
	class FEditor_Graphs;
	class FEditor_AnimGraph_Graphs;
}


/** An Animation Graph entry in an AnimNext module asset */
UCLASS(MinimalAPI, Category = "Animation Graphs", DisplayName = "Animation Graph")
class UAnimNextAnimationGraphEntry : public UUAFRigVMAssetEntry, public IUAFRigVMGraphInterface, public IUAFRigVMExportInterface
{
	GENERATED_BODY()

	friend class UUAFAnimGraph_EditorData;
	friend struct UE::UAF::Editor::FUtils;
	friend class UE::UAF::Editor::FAnimNextAnimGraphEditorModule;
	friend class UE::UAF::Tests::FEditor_Graphs;
	friend class UE::UAF::Tests::FEditor_AnimGraph_Graphs;

	// IAnimNextRigVMExportInterface interface
	virtual FAnimNextParamType GetExportType() const override;
	virtual FName GetExportName() const override;

	EUAFVariableScope GetExportScope() const;
	void SetExportScope(EUAFVariableScope InScope, bool bSetupUndoRedo = true);

	// UUAFRigVMAssetEntry interface
	virtual FName GetEntryName() const override;
	virtual void SetEntryName(FName InName, bool bSetupUndoRedo = true) override;

	// IAnimNextRigVMGraphInterface interface
	virtual const FName& GetGraphName() const override;
	virtual URigVMGraph* GetRigVMGraph() const override;
	virtual URigVMEdGraph* GetEdGraph() const override;
	virtual void SetRigVMGraph(URigVMGraph* InGraph) override;
	virtual void SetEdGraph(URigVMEdGraph* InGraph) override;

protected:
	/** Scope of the graph's entry point - whether it is visible outside this asset. Graphs cannot use Input scope. */
	UPROPERTY(EditAnywhere, Category = AnimationGraph, meta = (ValidEnumValues = "Internal, Local"))
	EUAFVariableScope Access = EUAFVariableScope::Local;

	/** The name of the graph */
	UPROPERTY(VisibleAnywhere, Category = AnimationGraph)
	FName GraphName;

	/** RigVM graph */
	UPROPERTY()
	TObjectPtr<URigVMGraph> Graph;

	/** Editor graph */
	UPROPERTY()
	TObjectPtr<UAnimNextEdGraph> EdGraph;
};
