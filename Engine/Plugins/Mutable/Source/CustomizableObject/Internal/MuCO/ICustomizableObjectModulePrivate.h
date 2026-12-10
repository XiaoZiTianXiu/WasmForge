// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "MuCO/ICustomizableObjectModule.h"

#include "Modules/ModuleManager.h"

namespace UE::Mutable
{
	struct FExternalOperation;
}


class ICustomizableObjectModulePrivate : public ICustomizableObjectModule
{
public:
	static ICustomizableObjectModulePrivate& Get()
	{
		return FModuleManager::LoadModuleChecked<ICustomizableObjectModulePrivate>("CustomizableObject");
	}
	
	virtual TSet<TStrongObjectPtr<const UScriptStruct>> GetRegisteredExternalOperations() const = 0;
};

