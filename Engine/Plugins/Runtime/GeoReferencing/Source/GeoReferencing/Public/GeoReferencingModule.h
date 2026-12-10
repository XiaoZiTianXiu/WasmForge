// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Modules/ModuleInterface.h"
#include "CoreMinimal.h"

GEOREFERENCING_API DECLARE_LOG_CATEGORY_EXTERN(LogGeoReferencing, Log, All);

/**
 *  FGeoReferencingModule
 */
class GEOREFERENCING_API FGeoReferencingModule : public IModuleInterface
{
public:
	FGeoReferencingModule() = default;

	virtual void StartupModule() override;
};