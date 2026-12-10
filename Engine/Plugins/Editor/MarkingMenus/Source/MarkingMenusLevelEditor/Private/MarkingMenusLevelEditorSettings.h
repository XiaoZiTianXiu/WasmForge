// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "CoreTypes.h"
#include "Engine/DeveloperSettings.h"
#include "Internationalization/Text.h"
#include "UObject/NameTypes.h"
#include "UObject/ObjectMacros.h"

#include "MarkingMenusLevelEditorSettings.generated.h"

class FEditorModeTools;

/** Per-user settings for the Level Editor marking menus. */
UCLASS(config=EditorSettings, globaluserconfig, meta=(DisplayName="Marking Menus - Level Editor"))
class UMarkingMenusLevelEditorSettings : public UDeveloperSettings
{
	GENERATED_BODY()

public:
	UMarkingMenusLevelEditorSettings();

	/** Open the Level Editor marking menus in every editor mode, ignoring Enabled In Editor Modes. */
	UPROPERTY(config, EditAnywhere, Category="Availability")
	bool bEnableInAllModes = false;

	/** Editor modes in which the Level Editor marking menus open. In any other mode their trigger keys keep their normal behavior. */
	UPROPERTY(config, EditAnywhere, Category="Availability", meta=(EditCondition="!bEnableInAllModes"))
	TArray<FName> EnabledInEditorModes;

	/** True when the triggers apply: bEnableInAllModes is set, or one of EnabledInEditorModes is active in InModeTools. */
	bool AreTriggersEnabled(const FEditorModeTools& InModeTools) const;

	/** Where the triggers apply, in words, with each editor mode by its display name (its ID when the mode is not registered). */
	FText GetAvailabilityDescription() const;

	virtual FName GetContainerName() const override;
	virtual FName GetCategoryName() const override;
};
