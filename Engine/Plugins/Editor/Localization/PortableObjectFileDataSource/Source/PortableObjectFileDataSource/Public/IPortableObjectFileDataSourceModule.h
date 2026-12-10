// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Delegates/Delegate.h"
#include "Modules/ModuleManager.h"

class IPortableObjectFileDataSourceModule : public IModuleInterface
{
public:
	static IPortableObjectFileDataSourceModule& Get()
	{
		return FModuleManager::LoadModuleChecked<IPortableObjectFileDataSourceModule>("PortableObjectFileDataSource");
	}
	
	static IPortableObjectFileDataSourceModule* GetPtr()
	{
		return FModuleManager::GetModulePtr<IPortableObjectFileDataSourceModule>("PortableObjectFileDataSource");
	}

	using FCanEditFileDelegate = TDelegate<bool(const FName InFilePath, const FString& InFilename, FText* OutErrorMsg)>;

	/**
	 * Register an override handler for the "CanEdit" logic for Portable Object files.
	 * Each handler is queried in turn to see if they all allow editing of the file, and editing is refused if any return false.
	 */
	virtual FDelegateHandle RegisterCanEditFileOverride(FCanEditFileDelegate&& Delegate) = 0;
	
	/**
	 * Unregister an override handler for the "CanEdit" logic for Portable Object files, as previously registered by RegisterCanEditFileOverride.
	 */
	virtual void UnregisterCanEditFileOverride(const FDelegateHandle& Handle) = 0;
};
