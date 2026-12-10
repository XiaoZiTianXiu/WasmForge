// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UAFUserDefinedTypeListeners.h"

#include "AnimNextRigVMAsset.h"
#include "AnimNextRigVMAssetEditorData.h"
#include "EdGraph/RigVMEdGraph.h"
#include "EdGraph/RigVMEdGraphNode.h"
#include "Engine/UserDefinedEnum.h"
#include "Entries/AnimNextSharedVariablesEntry.h"
#include "Entries/AnimNextVariableEntry.h"
#include "Kismet2/EnumEditorUtils.h"
#include "RigVMEditorModule.h"
#include "RigVMModel/Nodes/RigVMVariableNode.h"
#include "RigVMModel/RigVMClient.h"
#include "RigVMModel/RigVMGraph.h"
#include "StructUtils/UserDefinedStruct.h"
#include "UAFCompilationScope.h"
#include "UObject/UObjectIterator.h"
#include "Variables/IAnimNextRigVMVariableInterface.h"
#include "Variables/StructDataCache.h"

namespace UE::UAF::Editor
{

FUAFUserDefinedStructListener::FUAFUserDefinedStructListener()
{
	OnPostUserDefinedStructChangedHandle = FRigVMEditorModule::OnPostUserDefinedStructChanged().AddRaw(this, &FUAFUserDefinedStructListener::OnPostUserDefinedStructChanged);
}

FUAFUserDefinedStructListener::~FUAFUserDefinedStructListener()
{
	FRigVMEditorModule::OnPostUserDefinedStructChanged().Remove(OnPostUserDefinedStructChangedHandle);
}

void FUAFUserDefinedStructListener::OnPostUserDefinedStructChanged(const UUserDefinedStruct* Changed)
{
	FUAFUserDefinedTypeChangeHelper::HandlePostChange(Changed);
}

void FUAFUserDefinedEnumListener::PostChange(const UUserDefinedEnum* Changed, FEnumEditorUtils::EEnumEditorChangeInfo /*ChangedType*/)
{
	FUAFUserDefinedTypeChangeHelper::HandlePostChange(Changed);
}

void FUAFUserDefinedTypeChangeHelper::HandlePostChange(const UObject* ChangedTypeObject)
{
	if (!ChangedTypeObject)
	{
		return;
	}

	// Rebuild cached property descriptors before any consumer recompile reads them.
	if (const UScriptStruct* ChangedStruct = Cast<UScriptStruct>(ChangedTypeObject))
	{
		FStructDataCache::RebuildStructInfo(ChangedStruct);
	}

	TSet<UUAFRigVMAssetEditorData*> SourceEditorData;
	TArray<UAnimNextVariableEntry*> AffectedEntries;
	for (TObjectIterator<UAnimNextVariableEntry> It(RF_ClassDefaultObject | RF_Transient, EInternalObjectFlags::Garbage); It; ++It)
	{
		UAnimNextVariableEntry* Entry = *It;
		if (!IsValid(Entry))
		{
			continue;
		}
		const IUAFRigVMVariableInterface* VariableInterface = Cast<IUAFRigVMVariableInterface>(Entry);
		if (!VariableInterface || VariableInterface->GetType().GetValueTypeObject() != ChangedTypeObject)
		{
			continue;
		}
		UUAFRigVMAssetEditorData* OwnerEditorData = Entry->GetTypedOuter<UUAFRigVMAssetEditorData>();
		if (!IsValid(OwnerEditorData))
		{
			continue;
		}
		AffectedEntries.Add(Entry);
		SourceEditorData.Add(OwnerEditorData);
	}

	// Shared-variable entries hold the struct directly, not through the variable interface.
	for (TObjectIterator<UUAFSharedVariablesEntry> It(RF_ClassDefaultObject | RF_Transient, EInternalObjectFlags::Garbage); It; ++It)
	{
		if (!IsValid(*It) || It->GetStruct() != ChangedTypeObject)
		{
			continue;
		}
		if (UUAFRigVMAssetEditorData* OwnerEditorData = It->GetTypedOuter<UUAFRigVMAssetEditorData>())
		{
			if (IsValid(OwnerEditorData))
			{
				SourceEditorData.Add(OwnerEditorData);
			}
		}
	}

	// Collect first so we can batch the compile in a single scope.
	TArray<UUAFRigVMAsset*> AssetsToCompile;
	AssetsToCompile.Reserve(SourceEditorData.Num());
	for (UUAFRigVMAssetEditorData* EditorData : SourceEditorData)
	{
		if (UUAFRigVMAsset* OwnerAsset = EditorData->GetTypedOuter<UUAFRigVMAsset>())
		{
			if (IsValid(OwnerAsset))
			{
				AssetsToCompile.Add(OwnerAsset);
			}
		}
	}

	UncookedOnly::FCompilationScope CompilationScope(AssetsToCompile);

	for (UAnimNextVariableEntry* Entry : AffectedEntries)
	{
		Entry->BroadcastModified(EAnimNextEditorDataNotifType::UserDefinedTypeChanged);
	}

	// Per-pin events are swallowed during the bulk pin refresh, so reconstruct each node from the live model.
	if (ChangedTypeObject->IsA<UUserDefinedStruct>())
	{
		for (UUAFRigVMAssetEditorData* EditorData : SourceEditorData)
		{
			EditorData->ReconstructAllNodes();
		}
	}

	for (UUAFRigVMAsset* OwnerAsset : AssetsToCompile)
	{
		// Drop stale property pointers cached against the pre-recompile struct.
		OwnerAsset->RecreateCachedMemory();
		UncookedOnly::Compilation::RequestAssetCompilation(OwnerAsset);
	}
}

}
