// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Animation/WidgetAnimation.h"
#include "Blueprint/UserWidget.h"
#include "Components/Image.h"
#include "Components/ScrollBox.h"
#include "Components/TextBlock.h"
#include "Components/Widget.h"
#include "Extensions/UIComponent.h"
#include "UObject/ObjectMacros.h"
#include "UObject/ObjectPtr.h"

#include "UMGEditorTestWidgets.generated.h"

/**
 * Base UIComponent used to test hierarchy-conflict error reporting in AddUIComponent.
 * UUMGEditorTestDerivedUIComponent inherits from this class.
 */
UCLASS()
class UUMGEditorTestBaseUIComponent : public UUIComponent
{
	GENERATED_BODY()
};

/**
 * Derived UIComponent used alongside UUMGEditorTestBaseUIComponent to trigger the
 * "component in the same class hierarchy" error path in AddUIComponent.
 */
UCLASS()
class UUMGEditorTestDerivedUIComponent : public UUMGEditorTestBaseUIComponent
{
	GENERATED_BODY()
};

/**
 * Test parent widget with BindWidget properties for generic testing.
 * Used by the BindWidget and CompileErrors test groups to validate subsystem
 * behavior with parent classes that have BindWidget requirements,
 * without depending on any game-specific classes.
 */
UCLASS()
class UUMGEditorTestWidgetWithBindings : public UUserWidget
{
	GENERATED_BODY()

public:
	/** Mandatory BindWidget - compiler errors if not present in child blueprint. */
	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UTextBlock> RequiredText = nullptr;

	/** Mandatory BindWidget - compiler errors if not present in child blueprint. */
	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UImage> RequiredImage = nullptr;

	/** Optional BindWidget - compiler notes but does not error. */
	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UImage> OptionalIcon = nullptr;

	/** Regular property (not BindWidget) for name-collision testing. */
	UPROPERTY()
	TObjectPtr<UWidget> InternalRef = nullptr;
};

/** Test parent widget with an optional BindWidgetAnim property, for animation binding requirements. */
UCLASS()
class UUMGEditorTestWidgetWithAnimBinding : public UUserWidget
{
	GENERATED_BODY()

public:
	/** Optional BindWidgetAnim, so a child blueprint without the animation still compiles. */
	UPROPERTY(Transient, meta = (BindWidgetAnimOptional))
	TObjectPtr<UWidgetAnimation> IntroAnim = nullptr;
};

/**
 * Test-only panel subclass of UScrollBox with no Navigation* meta of its own. Used to verify that
 * GetContainerWidgetNavigationDoc walks the class chain so panel subclasses inherit their parent's docs
 * without having to redeclare anything.
 */
UCLASS()
class UUMGEditorTestNavDocInheritsFromScrollBox : public UScrollBox
{
	GENERATED_BODY()
};

/**
 * Test-only panel subclass of UScrollBox that overrides only NavigationChildFocusPolicy. Used to verify
 * that GetContainerWidgetNavigationDoc resolves each Navigation* field independently - the overridden
 * child-focus policy is taken from the subclass while every other field is inherited from UScrollBox.
 */
UCLASS(meta = (
	NavigationChildFocusPolicy = "TestChildFocusPolicyOverride"
))
class UUMGEditorTestNavDocPartialOverrideFromScrollBox : public UScrollBox
{
	GENERATED_BODY()
};
