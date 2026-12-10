// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Modules/ModuleInterface.h"
#include "Templates/SubclassOf.h"

class IAssetRegistry;

class IControlRigModule : public IModuleInterface
{
public:
	/**
	 * Returns the AssetRegistry interface cached by the module at startup, or nullptr if it was not
	 * available yet. The pointer is obtained once on the game thread (see FControlRigModule::StartupModule)
	 * so callers running on async-loading / cook worker threads can read it without going through
	 * FModuleManager, which refuses module loads off the game thread. The returned interface's own
	 * thread-safety rules still apply (read-locked queries only - avoid recursive-class filters off-thread).
	 */
	virtual IAssetRegistry* GetAssetRegistry() const = 0;
};
