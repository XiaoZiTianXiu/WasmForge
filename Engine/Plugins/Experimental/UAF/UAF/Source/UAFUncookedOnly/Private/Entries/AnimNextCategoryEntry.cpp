// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Entries/AnimNextCategoryEntry.h"
#include "AnimNextRigVMAssetEditorData.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(AnimNextCategoryEntry)

void UAnimNextCategoryEntry::Initialize(UUAFRigVMAssetEditorData* InEditorData)
{
	Super::Initialize(InEditorData);
}

void UAnimNextCategoryEntry::SetEntryName(FName InName, bool bSetupUndoRedo)
{
	if(bSetupUndoRedo)
	{
		Modify();
	}

	CategoryName = InName;
	BroadcastModified(EAnimNextEditorDataNotifType::EntryRenamed);
}
