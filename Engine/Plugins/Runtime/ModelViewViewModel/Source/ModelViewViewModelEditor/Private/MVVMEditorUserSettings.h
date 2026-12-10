// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Engine/DeveloperSettings.h"

#include "MVVMEditorUserSettings.generated.h"

/**
 * Per-user MVVM editor preferences, saved to EditorPerProjectUserSettings.
 * Shown in Editor Preferences under Content Editors.
 */
UCLASS(MinimalAPI, config=EditorPerProjectUserSettings)
class UMVVMEditorUserSettings : public UDeveloperSettings
{
	GENERATED_BODY()

public:
	//~ Begin UDeveloperSettings interface
	virtual FName GetContainerName() const override;
	virtual FName GetCategoryName() const override;
	virtual FText GetSectionText() const override;
	//~ End UDeveloperSettings interface

	virtual void PostEditChangeProperty(FPropertyChangedEvent& PropertyChangedEvent) override;

	/**
	 * Opt-in for the View Bindings design-time preview. While off, the panel's preview toggle
	 * is hidden and bindings are never evaluated against or written to the design-time widget,
	 * regardless of the project-level default or any per-WBP toggle state.
	 */
	UPROPERTY(EditAnywhere, config, Category = "Designer Preview", meta = (DisplayName = "Enable Design-Time View Model Preview"))
	bool bEnableDesignTimeViewModelPreview = false;
};
