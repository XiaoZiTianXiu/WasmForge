// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Graph/AnimNextAnimationGraph_EditorData.h"

#include "AnimNextStateTree_EditorData.generated.h"

UCLASS()
class UAFSTATETREEUNCOOKEDONLY_API UAnimNextStateTree_EditorData : public UUAFAnimGraph_EditorData
{
	GENERATED_BODY()
	
protected:
	virtual TSubclassOf<UAssetUserData> GetAssetUserDataClass() const override;

	friend class UAnimNextStateTreeFactory;
	friend class UAnimNextStateTreeTreeEditorData;

	// IRigVMClientHost interface
	virtual void RecompileVM() override;
	
	// UUAFRigVMAssetEditorData interface
	virtual TConstArrayView<TSubclassOf<UUAFRigVMAssetEntry>> GetEntryClasses() const override;
	virtual TConstArrayView<EUAFVariableScope> GetAllowedVariableScopes() const override;
	virtual void OnPreCompileAsset(FRigVMCompileSettings& InSettings) override;
	virtual void ForEachBindingProperty(const UStruct* InMatchType, UE::UAF::UncookedOnly::FBindableVisitor InVisitor) const override;
	virtual bool MutateBindableAtSite(const UE::UAF::UncookedOnly::FUAFBindingSite& InSite, TFunctionRef<void(FBindableValueBase*)> InMutate, bool bSetupUndoRedo) override;
	virtual void OnPreCompileGetProgrammaticGraphs(const FRigVMCompileSettings& InSettings, FAnimNextGetGraphCompileContext& OutCompileContext) override;
	virtual void OnPostCompileVariables(const FRigVMCompileSettings& InSettings, const FAnimNextGetVariableCompileContext& InCompileContext) override;

private:
	// Property bag that forms the root parameters. Consists of all combined variables from shared variable assets/structs.
	UPROPERTY()
	FInstancedPropertyBag CombinedVariablesPropertyBag;
};