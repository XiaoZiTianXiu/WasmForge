// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Templates/SharedPointer.h"
#include "Modules/ModuleInterface.h"

/**
 * Interface for the 'ElectraHTTPStream' module.
 */
class IElectraHTTPStreamModule : public IModuleInterface
{
public:
	virtual ~IElectraHTTPStreamModule() = default;
};
