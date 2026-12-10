// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once
#include "UObject/Object.h"
#include "UObject/ObjectMacros.h"

#include "LiveLinkOverNDisplaySettings.generated.h"

/** LiveLink over nDisplay settings. Script edits (edit_property, set_editor_property) are saved to the project's user Engine.ini. */
UCLASS(config=Engine, BlueprintType)
class LIVELINKOVERNDISPLAY_API ULiveLinkOverNDisplaySettings : public UObject
{
	GENERATED_BODY()

public:
	ULiveLinkOverNDisplaySettings();

#if WITH_EDITOR
	//~ Begin UObject interface
	virtual void PostEditChangeProperty(FPropertyChangedEvent& PropertyChangedEvent) override;
	//~ End UObject interface
#endif

	/** Whether or not LiveLink over NDisplay is enabled, from command line first or from project settings */
	bool IsLiveLinkOverNDisplayEnabled() const { return bIsEnabledFromCommandLine.IsSet() ? bIsEnabledFromCommandLine.GetValue() : bIsEnabled; }

protected:
	/** 
	 * Enables nDisplay specific LiveLink subjects management across nDisplay cluster. 
	 * @note Can be overrided via the command line using -EnableLiveLinkOverNDisplay=false
	 */
	UPROPERTY(config, EditAnywhere, Category = "LiveLinkOverNDisplay Settings")
	bool bIsEnabled = true;

	/** Command line override value if it was set on the command line */
	TOptional<bool> bIsEnabledFromCommandLine;
};

