// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UAFRigVMAssetEditorDataCustomization.h"

#include "AnimNextRigVMAssetEditorData.h"
#include "DetailCategoryBuilder.h"
#include "DetailLayoutBuilder.h"
#include "SharedVariablesEntryCustomization.h"

#define LOCTEXT_NAMESPACE "UAFRigVMAssetEditorDataCustomization"

namespace UE::UAF::Editor
{

TSharedRef<IDetailCustomization> FUAFRigVMAssetEditorDataCustomization::MakeInstance()
{
	return MakeShared<FUAFRigVMAssetEditorDataCustomization>();
}

void FUAFRigVMAssetEditorDataCustomization::CustomizeDetails(IDetailLayoutBuilder& DetailBuilder)
{
	TArray<TWeakObjectPtr<UObject>> ObjectsBeingCustomized;
	DetailBuilder.GetObjectsBeingCustomized(ObjectsBeingCustomized);
	if (ObjectsBeingCustomized.Num() == 0)
	{
		return;
	}
	
	TArray<UUAFRigVMAssetEditorData*> EditorDatas;
	for (const TWeakObjectPtr<UObject>& WeakObject : ObjectsBeingCustomized)
	{
		if (UUAFRigVMAssetEditorData* EditorData = Cast<UUAFRigVMAssetEditorData>(WeakObject.Get()))
		{
			EditorDatas.AddUnique(EditorData);
		}
	}
	if (EditorDatas.IsEmpty())
	{
		return;
	}

	if (EditorDatas.Num() == 1)
	{
		WeakEditorData = EditorDatas[0];
	}

	static const FName SharedVariableReferencesCategoryName(TEXT("SharedVariableReferences"));
	IDetailCategoryBuilder& Category = DetailBuilder.EditCategory(SharedVariableReferencesCategoryName,	LOCTEXT("SharedVariableReferencesCategory", "Shared Variable References"),ECategoryPriority::Important);
	FSharedVariablesEntryCustomization::BuildSharedVariableReferencesCategory(Category, EditorDatas, {}, WeakLayoutBuilder);
}

void FUAFRigVMAssetEditorDataCustomization::CustomizeDetails(const TSharedPtr<IDetailLayoutBuilder>& DetailBuilder)
{
	WeakLayoutBuilder = DetailBuilder;
	CustomizeDetails(*DetailBuilder);
}

}

#undef LOCTEXT_NAMESPACE
