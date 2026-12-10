// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Modules/ModuleManager.h"


namespace UE::OSC
{
	class FModule : public IModuleInterface
	{
	public:
		virtual void StartupModule() override;
	};
} // namespace UE::OSC
