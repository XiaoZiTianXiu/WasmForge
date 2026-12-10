// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once


#include "CommonTextBlock.h"
#include "CommonButtonBase.h"
#include "CommonBorder.h"
#include "CommonUIEditorSettings.generated.h"

#define UE_API COMMONUI_API

/**
 * Identifies an editor FUICommandInfo by its binding context and command name. Used by
 * UCommonUIActionRouterBase in PIE to decide which editor shortcuts should pass through to
 * the editor when a CommonUI menu would otherwise consume the input.
 */
#if WITH_EDITORONLY_DATA 
USTRUCT()
struct FCommonUIEditorPassthroughCommand
{
	GENERATED_BODY()

	/** Binding context the command lives in (e.g. "PlayWorld", "MainFrame"). */
	UPROPERTY(EditAnywhere, Category = "Editor Input")
	FName BindingContext;

	/** Command name within the binding context (e.g. "StopPlaySession", "ToggleFullscreen"). */
	UPROPERTY(EditAnywhere, Category = "Editor Input")
	FName CommandName;
};
#endif

UCLASS(MinimalAPI, config = Editor, defaultconfig)
class UCommonUIEditorSettings : public UObject
{
	GENERATED_BODY()

public:
	UE_API UCommonUIEditorSettings(const FObjectInitializer& Initializer);
#if WITH_EDITOR
	/* Called to load CommonUIEditorSettings data */
	UE_API void LoadData();

	UE_API virtual void PostEditChangeProperty(struct FPropertyChangedEvent& PropertyChangedEvent) override;
	
	/*  Template Styles - Only accessible in editor builds should be transfered to new widgets in OnCreationFromPalette() overrides */
	UE_API const TSubclassOf<UCommonTextStyle>& GetTemplateTextStyle() const;

	UE_API const TSubclassOf<UCommonButtonStyle>& GetTemplateButtonStyle() const;

	UE_API const TSubclassOf<UCommonBorderStyle>& GetTemplateBorderStyle() const;

	UE_API bool GetPassthroughStopPlaySession() const;

	UE_API const TArray<FCommonUIEditorPassthroughCommand>& GetEditorPassthroughCommands() const;

private:
	void LoadEditorData();
#endif

private:
	/** Newly created CommonText Widgets will use this style. */
	UPROPERTY(config, EditAnywhere, Category = "Text")
	TSoftClassPtr<UCommonTextStyle> TemplateTextStyle;

	/** Newly created CommonButton Widgets will use this style. */
	UPROPERTY(config, EditAnywhere, Category = "Buttons")
	TSoftClassPtr<UCommonButtonStyle> TemplateButtonStyle;

	/** Newly created CommonBorder Widgets will use this style. */
	UPROPERTY(config, EditAnywhere, Category = "Border")
	TSoftClassPtr<UCommonBorderStyle> TemplateBorderStyle;

#if WITH_EDITORONLY_DATA

	/** If true, the StopPlaySession editor command will always pass through to the editor in PIE. */
	UPROPERTY(config, EditAnywhere, Category = "Editor Input")
	bool bPassthroughStopPlaySession = true;

	/** Additional editor commands that the CommonUI action router should pass through to the editor in PIE rather than consuming. */
	UPROPERTY(config, EditAnywhere, Category = "Editor Input")
	TArray<FCommonUIEditorPassthroughCommand> EditorPassthroughCommands;

	UPROPERTY(Transient)
	TSubclassOf<UCommonTextStyle> TemplateTextStyleClass;

	UPROPERTY(Transient)
	TSubclassOf<UCommonButtonStyle> TemplateButtonStyleClass;

	UPROPERTY(Transient)
	TSubclassOf<UCommonBorderStyle> TemplateBorderStyleClass;
#endif
private:
	bool bDefaultDataLoaded;
};

#undef UE_API
