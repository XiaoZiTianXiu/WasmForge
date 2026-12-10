// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Variables/AnimNextSharedVariables_EditorData.h"

#include "Entries/AnimNextSharedVariablesEntry.h"
#include "Entries/AnimNextVariableEntry.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(AnimNextSharedVariables_EditorData)

TConstArrayView<EUAFVariableScope> UUAFSharedVariables_EditorData::GetAllowedVariableScopes() const
{
	// Derived asset types must not inherit Input capability; they opt in with their own override
	if (GetClass() == UUAFSharedVariables_EditorData::StaticClass())
	{
		static const EUAFVariableScope AllScopes[] = { EUAFVariableScope::Input, EUAFVariableScope::Output, EUAFVariableScope::Internal, EUAFVariableScope::Local };
		return AllScopes;
	}
	return Super::GetAllowedVariableScopes();
}

TConstArrayView<TSubclassOf<UUAFRigVMAssetEntry>> UUAFSharedVariables_EditorData::GetEntryClasses() const
{
	static const TSubclassOf<UUAFRigVMAssetEntry> Classes[] =
	{
		UAnimNextVariableEntry::StaticClass(),
		UUAFSharedVariablesEntry::StaticClass(),
	};

	return Classes;
}

void UUAFSharedVariables_EditorData::CustomizeNewAssetEntry(UUAFRigVMAssetEntry* InNewEntry) const
{
	UAnimNextVariableEntry* VariableEntry = Cast<UAnimNextVariableEntry>(InNewEntry);
	if(VariableEntry == nullptr)
	{
		return;
	}
	
	const bool bIsSharedVariables = ExactCast<UUAFSharedVariables_EditorData>(this) != nullptr;
	if(!bIsSharedVariables)
	{
		return;
	}

	// New variables in 'pure' shared variables assets default to cross-asset visible;
	// authors opt individual variables up to Input
	VariableEntry->SetVariableScope(EUAFVariableScope::Internal, false);
}
