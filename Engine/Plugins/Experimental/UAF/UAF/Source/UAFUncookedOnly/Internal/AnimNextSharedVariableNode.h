// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Entries/AnimNextSharedVariablesEntry.h"
#include "RigVMModel/Nodes/RigVMVariableNode.h"
#include "AnimNextSharedVariableNode.generated.h"

class UUAFSharedVariables;
class UAnimNextControllerBase;
class UUAFRigVMAssetEditorData;

namespace UE::UAF::UncookedOnly
{
struct FUtils;
}

namespace UE::UAF::Editor
{
class FAnimNextEditorModule;
}

UCLASS()
class UUAFSharedVariableNode : public URigVMVariableNode
{
	GENERATED_BODY()

	// URigVMVariableNode interface
	virtual FString GetNodeSubTitle() const override;
	virtual void PostLoad() override;
	virtual void Serialize(FArchive& Ar) override;

private:
	void UpdateCachedVariableGUID();

private:
	friend UAnimNextControllerBase;
	friend UE::UAF::UncookedOnly::FUtils;
	friend UE::UAF::Editor::FAnimNextEditorModule;
	friend UUAFRigVMAssetEditorData;

	UPROPERTY()
	TObjectPtr<const UUAFSharedVariables> Asset;

	UPROPERTY()
	TObjectPtr<const UScriptStruct> Struct;

	UPROPERTY()
	TScriptInterface<const IRigVMRuntimeAssetInterface> RigVMAsset;
	
	UPROPERTY()
	EAnimNextSharedVariablesType Type;
	
	UPROPERTY()
	FGuid CachedGuid;
};
