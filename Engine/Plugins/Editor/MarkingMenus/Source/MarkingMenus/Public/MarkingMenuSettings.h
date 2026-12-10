// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "CoreTypes.h"
#include "Engine/DeveloperSettings.h"
#include "MarkingMenuCustomization.h"
#include "UObject/NameTypes.h"
#include "UObject/ObjectMacros.h"

#include "MarkingMenuSettings.generated.h"

/**
 * Per-user tuning for marking menus. All distances are in Slate units (DPI-scaled pixels), so
 * they feel the same on monitors with different scale factors.
 */
UCLASS(MinimalAPI, config=EditorSettings, globaluserconfig, meta=(DisplayName="Marking Menus"))
class UMarkingMenuUserSettings : public UDeveloperSettings
{
	GENERATED_BODY()

public:
	static constexpr float DefaultHoldDelaySeconds = 0.2f;
	static constexpr float DefaultDeadZone = 8.0f;
	static constexpr float DefaultSelectionRadius = 24.0f;

	/** How long the trigger must be held before the menu pops up. */
	UPROPERTY(config, EditAnywhere, Category="Timing", meta=(ClampMin="0.05", ClampMax="1.0", Units="Seconds"))
	float HoldDelaySeconds = DefaultHoldDelaySeconds;

	/** Cursor travel in Slate units before a direction is picked. */
	UPROPERTY(config, EditAnywhere, Category="Gesture", meta=(ClampMin="1.0"))
	float DeadZone = DefaultDeadZone;

	/** Cursor travel in Slate units that selects an entry. */
	UPROPERTY(config, EditAnywhere, Category="Gesture", meta=(ClampMin="4.0"))
	float SelectionRadius = DefaultSelectionRadius;

	/** The user's changes per menu. Edits apply the next time a menu opens. */
	UPROPERTY(config, EditAnywhere, Category="Menus", meta=(TitleProperty="MenuName"))
	TArray<FMarkingMenuCustomization> Menus;

	/** The menus the user created. Their layouts live in Menus under the same MenuName. */
	UPROPERTY(config, EditAnywhere, Category="Menus", meta=(TitleProperty="DisplayName"))
	TArray<FMarkingMenuCustomMenu> CustomMenus;

	/** Per-trigger enable and input override. A trigger without an entry is enabled and keeps its command's input. */
	UPROPERTY(config, EditAnywhere, Category="Triggers", meta=(TitleProperty="TriggerName"))
	TArray<FMarkingMenuTriggerOverride> Triggers;

	/** The first customization for InMenuName, or null. The pointer is only valid until the settings change. */
	MARKINGMENUS_API const FMarkingMenuCustomization* FindMenuCustomization(FName InMenuName) const;

	/** The first custom menu named InMenuName, or null. The pointer is only valid until the settings change. */
	MARKINGMENUS_API const FMarkingMenuCustomMenu* FindCustomMenu(FName InMenuName) const;

	/** The first override for InTriggerName, or null. The pointer is only valid until the settings change. */
	MARKINGMENUS_API const FMarkingMenuTriggerOverride* FindTriggerOverride(FName InTriggerName) const;

	virtual FName GetContainerName() const override;
	virtual FName GetCategoryName() const override;

#if WITH_EDITOR
	/**
	 * On the CDO, which is the settings object the panel and scripts edit, saves the config, re-syncs the custom menus
	 * and broadcasts that the settings changed. This covers an edit in the settings editor, undo and redo (which reach
	 * here through PostEditUndo), and a config reload. Any other object only runs the base behavior, so a test's
	 * settings never write the user's config.
	 */
	virtual void PostEditChangeProperty(FPropertyChangedEvent& InEvent) override;
#endif
};
