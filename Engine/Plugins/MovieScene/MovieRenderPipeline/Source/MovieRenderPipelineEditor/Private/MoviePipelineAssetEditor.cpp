// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MoviePipelineAssetEditor.h"
#include "MoviePipelineConfigAssetEditor.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(MoviePipelineAssetEditor)

TSharedPtr<FBaseAssetToolkit> UMoviePipelineAssetEditor::CreateToolkit()
{
	return MakeShared<FMoviePipelineConfigAssetEditor>(this);
}

void UMoviePipelineAssetEditor::GetObjectsToEdit(TArray<UObject*>& InObjectsToEdit)
{
	InObjectsToEdit.Add(ObjectToEdit);
}

void UMoviePipelineAssetEditor::SetObjectToEdit(UObject* InObject)
{
	ObjectToEdit = InObject;
}
