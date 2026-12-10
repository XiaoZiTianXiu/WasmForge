// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Modules/ModuleManager.h"

class FSQLiteCore : public IModuleInterface
{
public:
	/** IModuleInterface implementation */
	virtual void StartupModule() override;
	virtual void ShutdownModule() override;

	/** Initialize SQLite (if it hasn't been already) */
	static void StaticInitializeSQLite();

	/** Shutdown SQLite (if it was initialized) */
	static void StaticShutdownSQLite();

private:
	/** True if SQLite has been initialized */
	static bool bInitializedSQLite;
};
