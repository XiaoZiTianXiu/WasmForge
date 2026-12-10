// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MetaHumanPerformanceEditor.h"
#include "MetaHumanPerformanceEditorToolkit.h"
#include "MetaHumanPerformance.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(MetaHumanPerformanceEditor)

void UMetaHumanPerformanceEditor::GetObjectsToEdit(TArray<UObject*>& InObjectsToEdit)
{
	InObjectsToEdit.Add(ObjectToEdit);
}

TSharedPtr<FBaseAssetToolkit> UMetaHumanPerformanceEditor::CreateToolkit()
{
	return MakeShared<FMetaHumanPerformanceEditorToolkit>(this);
}

void UMetaHumanPerformanceEditor::SetObjectToEdit(UObject* InObject)
{
	ObjectToEdit = InObject;
}
