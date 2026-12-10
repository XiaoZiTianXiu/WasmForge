// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MetaHumanDefaultPipelineUEFN.h"

#include "MetaHumanCollectionEditorPipeline.h"

#if WITH_EDITOR

constexpr FStringView DefaultUEFNPipeline = TEXTVIEW("/Script/MetaHumanDefaultEditorPipeline.MetaHumanDefaultEditorPipelineUEFN");

void UMetaHumanDefaultPipelineUEFN::SetDefaultEditorPipeline()
{
	EditorPipeline = nullptr;

	const TSoftClassPtr<UMetaHumanCollectionEditorPipeline> SoftEditorPipelineClass{ FSoftObjectPath(DefaultUEFNPipeline) };

	const TSubclassOf<UMetaHumanCollectionEditorPipeline> EditorPipelineClass(SoftEditorPipelineClass.Get());
	if (EditorPipelineClass)
	{
		EditorPipeline = NewObject<UMetaHumanCollectionEditorPipeline>(this, EditorPipelineClass);
	}
}

#endif
