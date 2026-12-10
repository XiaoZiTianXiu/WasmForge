// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once
#include "UObject/Object.h"
#include "UObject/ObjectMacros.h"
#include "DisplayClusterMessageInterceptionSettings.generated.h"


USTRUCT(BlueprintType)
struct FMessageInterceptionSettings
{
	GENERATED_BODY()

	/** 
	 * By default, interception is enabled and multi user interception is active
	 * Old config properties are not redirectable so by default, new system will be enabled
	 * fixing any discrepencies across the system with settings synchronization.
	 */

	/** Indicates if message interception is enabled. */
	UPROPERTY(config, EditAnywhere, BlueprintReadWrite, Category = "Interception Settings")
	bool bIsEnabled = true;

	/** Indicates whether messages from multi user are intercepted. */
	UPROPERTY(config, EditAnywhere, BlueprintReadWrite, Category = "Interception Settings", meta=(EditCondition = "bIsEnabled"))
	bool bInterceptMultiUserMessages = true;
	
	/** Maximum seconds to keep intercepted message to be synchronized across cluster. */
	UPROPERTY(config, EditAnywhere, BlueprintReadWrite, AdvancedDisplay, Category = "Interception Settings")
	float TimeoutSeconds = 1.0f;
};


/** nDisplay message interception settings. Script edits (edit_property, set_editor_property) are saved to the project's user Engine.ini. */
UCLASS(config=Engine, BlueprintType)
class DISPLAYCLUSTERMESSAGEINTERCEPTION_API UDisplayClusterMessageInterceptionSettings : public UObject
{
	GENERATED_BODY()

public:

#if WITH_EDITOR
	//~ Begin UObject interface
	virtual void PostEditChangeProperty(FPropertyChangedEvent& PropertyChangedEvent) override;
	//~ End UObject interface
#endif

	/**
	 * Settings related to interception. 
	 * @note Settings from primary node will be synchronized across the cluster
	 */
	UPROPERTY(config, EditAnywhere, Category = "Interception Settings", meta = (ShowOnlyInnerProperties))
	FMessageInterceptionSettings InterceptionSettings;
};