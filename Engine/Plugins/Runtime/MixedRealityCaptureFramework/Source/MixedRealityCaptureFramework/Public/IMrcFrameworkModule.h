// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Modules/ModuleInterface.h"
#include "HAL/IConsoleManager.h" // for TAutoConsoleVariable<>

class IConsoleVariable;

/**
 * 
 */
class IMrcFrameworkModule : public IModuleInterface
{
public:
	/** Virtual destructor. */
	virtual ~IMrcFrameworkModule() {}

	virtual class AMixedRealityCaptureActor* GetMixedRealityCaptureActor() { return nullptr; }
};

