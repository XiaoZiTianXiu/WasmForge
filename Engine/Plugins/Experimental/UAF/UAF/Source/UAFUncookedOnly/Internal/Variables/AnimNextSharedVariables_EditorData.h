// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "AnimNextExecuteContext.h"
#include "AnimNextRigVMAssetEditorData.h"
#include "AnimNextSharedVariables_EditorData.generated.h"

#define UE_API UAFUNCOOKEDONLY_API

class UUAFSharedVariablesFactory;

namespace UE::UAF::UncookedOnly
{
	struct FUtils;
}

/** Editor data for UAF shared variables */
UCLASS(MinimalAPI)
class UUAFSharedVariables_EditorData : public UUAFRigVMAssetEditorData
{
	GENERATED_BODY()

protected:
	// UUAFRigVMAssetEditorData interface
	virtual UScriptStruct* GetExecuteContextStruct() const override { return FAnimNextExecuteContext::StaticStruct(); }
	UE_API virtual TConstArrayView<TSubclassOf<UUAFRigVMAssetEntry>> GetEntryClasses() const override;
	UE_API virtual void CustomizeNewAssetEntry(UUAFRigVMAssetEntry* InNewEntry) const override;
	UE_API virtual TConstArrayView<EUAFVariableScope> GetAllowedVariableScopes() const override;

	friend class UUAFSharedVariablesFactory;
	friend UE::UAF::UncookedOnly::FUtils;
};

#undef UE_API
