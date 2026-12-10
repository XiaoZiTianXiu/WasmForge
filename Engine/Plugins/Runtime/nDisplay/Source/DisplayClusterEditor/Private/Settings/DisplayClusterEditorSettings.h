// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "UObject/Object.h"
#include "DisplayClusterEditorSettings.generated.h"


/**
 * Implements nDisplay settings (Project Settings > Plugins > nDisplay). Edits made from script with edit_property or
 * set_editor_property are saved to the project's DefaultEngine.ini, like edits in the Project Settings window, together
 * with the engine, game viewport, input and net driver classes they set in DefaultEngine, DefaultGame and DefaultInput.ini.
 * Saving clears those files' read-only flag. A script edit always applies to the session; a failed save is logged as an
 * error naming the file.
 **/
UCLASS(config = Engine, defaultconfig, BlueprintType)
class DISPLAYCLUSTEREDITOR_API UDisplayClusterEditorSettings : public UObject
{
	GENERATED_BODY()

protected:
	virtual void PostEditChangeProperty(struct FPropertyChangedEvent& PropertyChangedEvent) override;

protected:

	/** Used to set or reset additional nDisplay settings */
	UPROPERTY(config, EditAnywhere, Category = Main, meta = (ToolTip = "When enabled, automatically overrides some engine classes and settings", ConfigRestartRequired = true))
	bool bEnabled;

	/** When enabled, replaces the original NetDriver to DisplayClusterNetDriver, original NetConnection to DisplayClusterNetDriver */
	UPROPERTY(config, EditAnywhere, Category = Main, meta = (ToolTip = "When enabled, replaces the original NetDriver to DisplayClusterNetDriver, original NetConnection to DisplayClusterNetDriver", ConfigRestartRequired = true))
	bool bClusterReplicationEnabled;
};
