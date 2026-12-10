// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Modules/ModuleInterface.h"

#include "LockRegionTrack.h"

namespace ChaosInsights
{

	class FChaosInsightsUIModule : public IModuleInterface
	{
	public:
		// IModuleInterface interface
		virtual void StartupModule() override;
		virtual void ShutdownModule() override;

	private:
		FLockRegionsSharedState TimingViewExtender;
	};

}
