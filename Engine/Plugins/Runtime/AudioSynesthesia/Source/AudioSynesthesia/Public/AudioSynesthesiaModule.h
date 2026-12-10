// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Modules/ModuleInterface.h"
#include "LoudnessNRTFactory.h"
#include "ConstantQNRTFactory.h"
#include "OnsetNRTFactory.h"

#define UE_API AUDIOSYNESTHESIA_API

namespace Audio
{
	class FAudioSynesthesiaModule : public IModuleInterface
	{
	public:

		// IModuleInterface interface
		UE_API virtual void StartupModule() override;
		UE_API virtual void ShutdownModule() override;

	private:
		FLoudnessNRTFactory LoudnessFactory;
		FConstantQNRTFactory ConstantQFactory;
		FOnsetNRTFactory OnsetFactory;
	};
}

#undef UE_API
