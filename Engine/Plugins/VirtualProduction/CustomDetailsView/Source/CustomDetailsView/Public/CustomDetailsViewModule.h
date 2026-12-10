// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CustomDetailsViewArgs.h"
#include "ICustomDetailsView.h"
#include "Modules/ModuleInterface.h"
#include "Modules/ModuleManager.h"
#include "Templates/SharedPointer.h"

class ICustomDetailsViewModule : public IModuleInterface
{
public:
	static ICustomDetailsViewModule& Get()
	{
		return FModuleManager::LoadModuleChecked<ICustomDetailsViewModule>("CustomDetailsView");
	}

	static bool IsLoaded()
	{
		return FModuleManager::Get().IsModuleLoaded("CustomDetailsView");
	}

	virtual TSharedRef<ICustomDetailsView> CreateCustomDetailsView(const FCustomDetailsViewArgs& InArgs) = 0;
};
