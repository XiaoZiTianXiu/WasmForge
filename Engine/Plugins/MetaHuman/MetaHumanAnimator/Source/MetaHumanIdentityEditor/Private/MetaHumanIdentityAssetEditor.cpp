// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MetaHumanIdentityAssetEditor.h"
#include "MetaHumanIdentityAssetEditorToolkit.h"
#include "MetaHumanIdentity.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(MetaHumanIdentityAssetEditor)

void UMetaHumanIdentityAssetEditor::GetObjectsToEdit(TArray<UObject*>& InObjectsToEdit)
{
	InObjectsToEdit.Add(ObjectToEdit);
}

TSharedPtr<FBaseAssetToolkit> UMetaHumanIdentityAssetEditor::CreateToolkit()
{
	return MakeShared<FMetaHumanIdentityAssetEditorToolkit>(this);
}

void UMetaHumanIdentityAssetEditor::SetObjectToEdit(UObject* InObject)
{
	ObjectToEdit = CastChecked<UMetaHumanIdentity>(InObject);
}
