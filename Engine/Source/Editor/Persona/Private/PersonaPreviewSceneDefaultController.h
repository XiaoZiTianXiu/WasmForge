// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "PersonaPreviewSceneController.h"
#include "PersonaPreviewSceneDefaultController.generated.h"

UCLASS(DisplayName = "Default")
class UPersonaPreviewSceneDefaultController : public UPersonaPreviewSceneController
{
public:
	GENERATED_BODY()

	virtual void InitializeView(UPersonaPreviewSceneDescription* SceneDescription, IPersonaPreviewScene* PreviewScene) const;
	virtual void UninitializeView(UPersonaPreviewSceneDescription* SceneDescription, IPersonaPreviewScene* PreviewScene) const;
};
