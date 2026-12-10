// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "SmartObjectAssetEditor.h"

#include "SmartObjectAssetToolkit.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(SmartObjectAssetEditor)

void USmartObjectAssetEditor::GetObjectsToEdit(TArray<UObject*>& OutObjectsToEdit)
{
	OutObjectsToEdit.Add(ObjectToEdit);
}

void USmartObjectAssetEditor::SetObjectToEdit(UObject* InObject)
{
	ObjectToEdit = InObject;
}

TSharedPtr<FBaseAssetToolkit> USmartObjectAssetEditor::CreateToolkit()
{
	return MakeShared<FSmartObjectAssetToolkit>(this);
}

