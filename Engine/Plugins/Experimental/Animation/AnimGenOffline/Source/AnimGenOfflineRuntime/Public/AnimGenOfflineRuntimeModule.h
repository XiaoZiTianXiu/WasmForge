// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Modules/ModuleManager.h"

namespace UE::AnimGenOffline
{
	class FAnimGenOfflineRuntimeModule final : public IModuleInterface
	{
	public:
		//~ Begin IModuleInterface overrides.
		virtual void StartupModule() override;
		virtual void ShutdownModule() override;
		//~ End IModuleInterface overrides.
	};
} // namespace UE::AnimGenOffline
