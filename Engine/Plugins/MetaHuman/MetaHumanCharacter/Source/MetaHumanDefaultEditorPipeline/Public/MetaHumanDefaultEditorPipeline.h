// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "MetaHumanDefaultEditorPipelineBase.h"

#include "MetaHumanDefaultEditorPipeline.generated.h"

/**
 * Editor pipeline for UMetaHumanDefaultPipeline
 */
UCLASS(EditInlineNew)
class METAHUMANDEFAULTEDITORPIPELINE_API UMetaHumanDefaultEditorPipeline : public UMetaHumanDefaultEditorPipelineBase
{
	GENERATED_BODY()

public:
	virtual UBlueprint* WriteActorBlueprint(const FWriteBlueprintSettings& InWriteBlueprintSettings) const override;
	virtual bool UpdateActorBlueprint(const UMetaHumanInstance* InCharacterInstance, UBlueprint* InBlueprint) const override;
};
