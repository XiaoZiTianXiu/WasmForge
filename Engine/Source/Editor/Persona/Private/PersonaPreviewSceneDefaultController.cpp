// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "PersonaPreviewSceneDefaultController.h"
#include "AnimationEditorPreviewScene.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(PersonaPreviewSceneDefaultController)

void UPersonaPreviewSceneDefaultController::InitializeView(UPersonaPreviewSceneDescription* SceneDescription, IPersonaPreviewScene* PreviewScene) const
{
	PreviewScene->ShowDefaultMode();
}

void UPersonaPreviewSceneDefaultController::UninitializeView(UPersonaPreviewSceneDescription* SceneDescription, IPersonaPreviewScene* PreviewScene) const
{

}
