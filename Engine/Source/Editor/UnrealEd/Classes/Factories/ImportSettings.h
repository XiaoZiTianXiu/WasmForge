// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

/**
 * Base class for all factories to provide import settings
 * 
 * Supports filling the settings from a json file for automated importing
 */
class IImportSettingsParser
{
public:
	/**
	 * Parses settings data from a json object.  The format of the object is dependent on what the derived types expect
	 */
	virtual void ParseFromJson(TSharedRef<class FJsonObject> ImportSettingsJson) = 0;
};



