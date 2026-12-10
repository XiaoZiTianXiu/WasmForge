// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

// Includes
#include "Modules/ModuleInterface.h"
#include "Modules/ModuleManager.h"


/**
 * Module interface that plugins containing unit tests should use - to support hot reload properly
 */
class NETCODEUNITTEST_API FNUTModuleInterface : public IModuleInterface
{
private:
	/**
	 * Hide the default constructor, to force specification of module name
	 */
	FNUTModuleInterface()
		: ModuleName(nullptr)
	{
	}

public:
	/**
	 * Constructor which forces specification of the module name
	 */
	FNUTModuleInterface(const TCHAR* InModuleName)
		: ModuleName(InModuleName)
	{
	}

	virtual void StartupModule() override;

	virtual void ShutdownModule() override;


private:
	/** The name of the module, specified by subclass */
	const TCHAR* ModuleName;
};


/**
 * Public interface for the NetcodeUnitTest module
 */
class INetcodeUnitTest : public FNUTModuleInterface
{
public:
	INetcodeUnitTest()
		: FNUTModuleInterface(TEXT("NetcodeUnitTest"))
	{
	}

	static inline INetcodeUnitTest& Get()
	{
		return FModuleManager::LoadModuleChecked<INetcodeUnitTest>("NetcodeUnitTest");
	}

	static inline bool IsAvailable()
	{
		return FModuleManager::Get().IsModuleLoaded("NetcodeUnitTest");
	}
};

