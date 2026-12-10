// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "InterchangeEditorBlueprintPipelineBase.h"
#include "Editor.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(InterchangeEditorBlueprintPipelineBase)

UWorld* UInterchangeEditorPipelineBase::GetWorld() const
{
	if (GEditor)
	{
		return GEditor->GetEditorWorldContext(false).World();
	}

	return Super::GetWorld();
}
