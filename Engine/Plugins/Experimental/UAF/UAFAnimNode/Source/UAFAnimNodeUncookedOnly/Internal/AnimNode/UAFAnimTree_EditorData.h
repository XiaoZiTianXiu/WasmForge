// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Templates/SubclassOf.h"
#include "UObject/ObjectSaveContext.h"
#include "Variables/AnimNextSharedVariables_EditorData.h"

#include "UAFAnimTree_EditorData.generated.h"

#define UE_API UAFANIMNODEUNCOOKEDONLY_API

class FCompilerResultsLog;
class UAssetUserData;
class UUAFAnimTreeController;
class UUAFAnimTreeAssetFactory;
class UUAFAnimTreeEdGraph;
struct FRigVMCompileSettings;

namespace UE::UAF::UncookedOnly::AnimTreeGraph
{
	enum class ECompileReason : uint8;
}

/** Editor data for UAF Anim Node Trees */
UCLASS(MinimalAPI)
class UUAFAnimTree_EditorData : public UUAFSharedVariables_EditorData
{
	GENERATED_BODY()

	friend class UUAFAnimTreeAssetFactory;

public:
	UE_API UUAFAnimTree_EditorData();
	
	/** Create an anim tree graph */
	UE_API void CreateNewGraph();

	/**
	 * Get the authoring graph for this asset, creating it on first access for content authored before the graph
	 * editor existed. That migration reads the asset's NodeDesc, so it has to happen before anything bakes over it.
	 * The migration is never part of an open transaction, and it lays the new nodes out with estimated sizes.
	 */
	UE_API UUAFAnimTreeEdGraph* GetOrCreateGraph();

	/** The authoring graph, or null for an asset predating the graph editor that has not been migrated yet. */
	UUAFAnimTreeEdGraph* GetGraph() const
	{
		return Graph;
	}

	/** Called by graph nodes when an edit has invalidated the baked NodeDesc. */
	UE_API void NotifyAnimTreeGraphModified();

	/** The controller scripts edit this asset's graph through, created on first use. */
	UUAFAnimTreeController* GetOrCreateAnimTreeController();

	/** Every message the last compile of this asset reported, as the compiler results show them. */
	using Super::GetLastCompileMessages;

	// UObject interface
	UE_API virtual void PreSave(FObjectPreSaveContext ObjectSaveContext) override;

protected:
	// UUAFRigVMAssetEditorData interface
	UE_API virtual void OnPreCompileAsset(FRigVMCompileSettings& InSettings) override;
	UE_API virtual TConstArrayView<EUAFVariableScope> GetAllowedVariableScopes() const override;
	UE_API virtual TSubclassOf<UAssetUserData> GetAssetUserDataClass() const override;
	UE_API virtual void InitializeAssetUserData() override;
	UE_API virtual void ForEachBindingProperty(const UStruct* InMatchType, UE::UAF::UncookedOnly::FBindableVisitor InVisitor) const override;
	UE_API virtual bool MutateBindableAtSite(const UE::UAF::UncookedOnly::FUAFBindingSite& InSite, TFunctionRef<void(FBindableValueBase*)> InMutate, bool bSetupUndoRedo) override;
	UE_API virtual bool MutateOutputBindableAtSite(const UE::UAF::UncookedOnly::FUAFBindingSite& InSite, TFunctionRef<void(FBindableOutputBase*)> InMutate, bool bSetupUndoRedo) override;

private:
	friend class UUAFAnimTreeAssetFactory;

	/** Bakes the graph into the asset's NodeDesc. */
	void BakeGraphToNodeDesc(FCompilerResultsLog& Log, UE::UAF::UncookedOnly::AnimTreeGraph::ECompileReason Reason);

	/**
	 * The authoring graph.
	 * NonTransactional, since it is set once and never cleared. Otherwise undoing an edit recorded before a migration
	 * would set it back to null, and the next access would migrate again from a NodeDesc that predates the undo.
	 */
	UPROPERTY(NonTransactional)
	TObjectPtr<UUAFAnimTreeEdGraph> Graph;

	/**
	 * The scripting controller, see GetOrCreateAnimTreeController.
	 * Holds no authored data, so it is never saved.
	 * NonTransactional, so an undo cannot take the controller away from a script holding it.
	 */
	UPROPERTY(Transient, NonTransactional)
	TObjectPtr<UUAFAnimTreeController> Controller;
};


#undef UE_API
