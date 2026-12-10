// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "MultiUserServerUserPreferences.generated.h"

/**
 * 
 */
UCLASS(Config = MultiUserServerUserSettings, DefaultConfig)
class MULTIUSERSERVER_API UMultiUserServerUserPreferences : public UObject
{
	GENERATED_BODY()
public:
	
	static UMultiUserServerUserPreferences* GetSettings();

	UPROPERTY(Config)
	bool bWarnUserAboutMuting = true;

	UPROPERTY(Config)
	bool bWarnUserAboutUnmuting = true;
};
