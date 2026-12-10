// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AssetDefinition_CameraAnimationSequence.h"
#include "TemplateSequenceEditorToolkit.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(AssetDefinition_CameraAnimationSequence)

#define LOCTEXT_NAMESPACE "AssetTypeActions"

void UAssetDefinition_CameraAnimationSequence::InitializeToolkitParams(FTemplateSequenceToolkitParams& ToolkitParams) const
{
    UAssetDefinition_TemplateSequence::InitializeToolkitParams(ToolkitParams);

    ToolkitParams.bCanChangeBinding = false;
}

#undef LOCTEXT_NAMESPACE
