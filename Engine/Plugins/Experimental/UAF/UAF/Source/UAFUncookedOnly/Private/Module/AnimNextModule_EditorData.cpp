// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Module/AnimNextModule_EditorData.h"

#include "Compilation/AnimNextGetGraphCompileContext.h"
#include "Compilation/AnimNextProcessGraphCompileContext.h"
#include "ExternalPackageHelper.h"
#include "UncookedOnlyUtils.h"
#include "Module/AnimNextModule.h"
#include "Entries/AnimNextEventGraphEntry.h"
#include "Entries/AnimNextSharedVariablesEntry.h"
#include "Entries/AnimNextVariableEntry.h"
#include "String/ParseTokens.h"
#include "UObject/AssetRegistryTagsContext.h"
#include "UObject/LinkerLoad.h"
#include "Variables/AnimNextUniversalObjectLocatorBindingData.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(AnimNextModule_EditorData)

TConstArrayView<EUAFVariableScope> UUAFSystem_EditorData::GetAllowedVariableScopes() const
{
	// Derived system types keep the base default until they opt in with their own override
	if (GetClass() == UUAFSystem_EditorData::StaticClass())
	{
		static const EUAFVariableScope AllScopes[] = { EUAFVariableScope::Input, EUAFVariableScope::Output, EUAFVariableScope::Internal, EUAFVariableScope::Local };
		return AllScopes;
	}
	return Super::GetAllowedVariableScopes();
}

TConstArrayView<TSubclassOf<UUAFRigVMAssetEntry>> UUAFSystem_EditorData::GetEntryClasses() const
{
	static const TSubclassOf<UUAFRigVMAssetEntry> Classes[] =
	{
		UAnimNextEventGraphEntry::StaticClass(),
		UAnimNextVariableEntry::StaticClass(),
		UUAFSharedVariablesEntry::StaticClass(),
	};
	
	return Classes;
}

void UUAFSystem_EditorData::OnPreCompileAsset(FRigVMCompileSettings& InSettings)
{
	using namespace UE::UAF::UncookedOnly;

	UUAFSystem* Module = FUtils::GetAsset<UUAFSystem>(this);

	Module->Dependencies.Empty();
}

void UUAFSystem_EditorData::OnPreCompileGetProgrammaticGraphs(const FRigVMCompileSettings& InSettings, FAnimNextGetGraphCompileContext& OutCompileContext)
{
	using namespace UE::UAF::UncookedOnly;

	FUtils::CompileVariableBindings(InSettings, FUtils::GetAsset<UUAFSystem>(this), OutCompileContext.GetMutableProgrammaticGraphs());
}

void UUAFSystem_EditorData::OnPreCompileProcessGraphs(const FRigVMCompileSettings& InSettings, FAnimNextProcessGraphCompileContext& OutCompileContext)
{
	using namespace UE::UAF::UncookedOnly;

	UUAFSystem* Module = FUtils::GetAsset<UUAFSystem>(this);

	// Copy dependencies
	Module->Dependencies = Dependencies;
}

