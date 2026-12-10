// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "DatasmithImportOptions.h"


#include "DatasmithMVRImportOptions.generated.h"


UCLASS(Config = EditorPerProjectUserSettings)
class UDatasmithMVRImportOptions 
	: public UDatasmithOptionsBase
{
	GENERATED_BODY()

public:
	/** If set to true, datasmith elements that correspond to an entry in the MVR are replaced with GDTF Actors */
	UPROPERTY(Config, EditAnywhere, Category = MVR)
	bool bImportMVR = true;
};
