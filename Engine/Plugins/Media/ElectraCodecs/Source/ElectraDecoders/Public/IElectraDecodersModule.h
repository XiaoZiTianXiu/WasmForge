// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Modules/ModuleInterface.h"
#include "Modules/ModuleManager.h"

#include "IElectraCodecRegistry.h"

/**
 * Interface for the `ElectraDecodersModule` module.
 */
class IElectraDecodersModule : public IModuleInterface
{
public:
	virtual ~IElectraDecodersModule() = default;

	virtual void RegisterDecodersWithCodecFactory(IElectraCodecRegistry* InCodecFactoryToRegisterWith) = 0;
};
