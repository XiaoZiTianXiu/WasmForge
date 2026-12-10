// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "TemplateSequenceEditorSettings.generated.h"

/**
 * Template Sequence Editor settings.
 */
UCLASS(config=EditorPerProjectUserSettings)
class UTemplateSequenceEditorSettings
	: public UObject
{
	GENERATED_BODY()

public:

	UTemplateSequenceEditorSettings(const FObjectInitializer& ObjectInitializer);

	/** Whether to show "outdated assets" by default in the camera animation track's asset picker. */
	UPROPERTY(config)
	bool bShowOutdatedAssetsInCameraAnimationTrackEditor = false;

	/** Whether to set the viewport position as the initial value for additive camera sections. */
	UPROPERTY(config)
	bool bCameraInitiallyAdditiveToViewport = true;
};

