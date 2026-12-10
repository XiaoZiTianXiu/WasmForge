// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "ADMSpatialization.h"
#include "Modules/ModuleInterface.h"


namespace UE::ADM::Spatialization
{
	class ADMSPATIALIZATION_API FModule : public IModuleInterface
	{
	public:
		FADMSpatializationFactory& GetFactory();

		virtual void StartupModule() override;
		virtual void ShutdownModule() override;

	private:
		FADMSpatializationFactory SpatializationFactory;
	};
} // namespace UE::ADM::Spatialization
