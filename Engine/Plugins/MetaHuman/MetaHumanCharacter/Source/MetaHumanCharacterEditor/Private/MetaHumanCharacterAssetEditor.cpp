// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MetaHumanCharacterAssetEditor.h"
#include "MetaHumanCharacterEditorToolkit.h"
#include "MetaHumanCharacter.h"

UMetaHumanCharacterAssetEditor::UMetaHumanCharacterAssetEditor()
{
	EditorSessionGuid = FGuid::NewGuid();
}

void UMetaHumanCharacterAssetEditor::GetObjectsToEdit(TArray<UObject*>& OutObjectsToEdit)
{
	OutObjectsToEdit.Add(ObjectToEdit);
}

TSharedPtr<FBaseAssetToolkit> UMetaHumanCharacterAssetEditor::CreateToolkit()
{
	return MakeShared<FMetaHumanCharacterEditorToolkit>(this);
}

UMetaHumanCharacter* UMetaHumanCharacterAssetEditor::GetObjectToEdit() const
{
	return ObjectToEdit;
}

void UMetaHumanCharacterAssetEditor::SetObjectToEdit(UMetaHumanCharacter* InObjectToEdit)
{
	ObjectToEdit = InObjectToEdit;
}