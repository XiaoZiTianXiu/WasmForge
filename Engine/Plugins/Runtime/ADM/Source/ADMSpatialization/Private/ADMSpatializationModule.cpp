// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ADMSpatializationModule.h"

#include "ADMSpatializationSettings.h"
#include "ADMSpatializationLog.h"

DEFINE_LOG_CATEGORY(LogADMSpatialization);


namespace UE::ADM::Spatialization
{
	void FModule::StartupModule()
	{
		IModularFeatures::Get().RegisterModularFeature(IAudioSpatializationFactory::GetModularFeatureName(), &SpatializationFactory);

		if (const UADMSpatializationSettings* Settings = GetDefault<UADMSpatializationSettings>())
		{
			FIPv4Address IPAddress;
			if (FIPv4Address::Parse(Settings->IPAddress, IPAddress))
			{
				SpatializationFactory.SetSendIPEndpoint(FIPv4Endpoint(IPAddress, Settings->IPPort));
			}
			else
			{
				UE_LOGF(LogADMSpatialization, Display, "Failed to parse specified default ADM Spatialization client endpoint in developer settings. Default IP not set for ADM Spatialization.");
			}
		}
		else
		{
			UE_LOGF(LogADMSpatialization, Error, "Failed to find ADM Spatialization Developer Settings. Default IP not set for ADM Spatialization.");
		}

		// Enable aggregate devices so we can support large channel counts
		constexpr bool bEnable = true;
		FAudioDeviceManager::EnableAggregateDeviceSupport(bEnable);
	}

	void FModule::ShutdownModule()
	{
		IModularFeatures::Get().UnregisterModularFeature(IAudioSpatializationFactory::GetModularFeatureName(), &SpatializationFactory);
	};

	FADMSpatializationFactory& FModule::GetFactory()
	{
		return SpatializationFactory;
	}
} // namespace UE::ADM::Spatialization

IMPLEMENT_MODULE(UE::ADM::Spatialization::FModule, ADMSpatialization)
