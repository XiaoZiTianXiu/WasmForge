// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Modules/ModuleInterface.h"
#include "Modules/ModuleManager.h"

class ILocalizationServiceProvider;

/**
 * Interface for localization dashboard module.
 */
class ILocalizationDashboardModule
	: public IModuleInterface
{
public:
	/** Virtual destructor. */
	virtual ~ILocalizationDashboardModule() = default;

	/**
	 * Shows the localization dashboard UI.
	 */
	virtual void Show() = 0;

	virtual const TArray<ILocalizationServiceProvider*>& GetLocalizationServiceProviders() const = 0;
	virtual ILocalizationServiceProvider* GetCurrentLocalizationServiceProvider() const = 0;

	static ILocalizationDashboardModule& Get()
	{
		return FModuleManager::LoadModuleChecked<ILocalizationDashboardModule>("LocalizationDashboard");
	}
};
