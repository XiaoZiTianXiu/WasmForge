// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ReplicationSessionPresetEditor.h"

#include "ReplicationSessionPresetEditorToolkit.h"

void UReplicationSessionPresetEditor::SetObjectToEdit(UObject* InObject)
{
	ObjectToEdit = InObject;
}

void UReplicationSessionPresetEditor::GetObjectsToEdit(TArray<UObject*>& OutObjectsToEdit)
{
	OutObjectsToEdit = { ObjectToEdit };
}

TSharedPtr<FBaseAssetToolkit> UReplicationSessionPresetEditor::CreateToolkit()
{
	return MakeShared<UE::MultiUserReplicationEditor::FReplicationSessionPresetEditorToolkit>(this);
}
