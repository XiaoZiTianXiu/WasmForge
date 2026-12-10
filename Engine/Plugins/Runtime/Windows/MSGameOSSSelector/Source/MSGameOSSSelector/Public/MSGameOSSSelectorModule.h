// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Modules/ModuleInterface.h"
#include "Modules/ModuleManager.h"

class MSGAMEOSSSELECTOR_API IMSGameOSSSelectorModule : public IModuleInterface
{
public:
	/**
	 * Singleton-like access to the OSS selector module instance
	 * @return Returns IMSGameOSSSelectorModule singleton instance, loading the module on demand if needed
	 */
	static inline IMSGameOSSSelectorModule& Get()
	{
		return FModuleManager::LoadModuleChecked<IMSGameOSSSelectorModule>("MSGameOSSSelector");
	}

	/**
	 * Returns whether the configuration patch was applied
	 */
	virtual bool HasModifiedConfiguration() const = 0;
};

