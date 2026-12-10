// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Modules/ModuleInterface.h"
#include "Modules/ModuleManager.h"
#include "ILiveLinkClient.h"
#include "LiveLinkPrivate.h"

FName ILiveLinkClient::ModularFeatureName = "ModularFeature_LiveLinkClient";

DEFINE_LOG_CATEGORY(LogLiveLinkRoles);

class FLiveLinkInterfaceModule : public IModuleInterface
{
public:
	virtual bool SupportsDynamicReloading() override
	{
		return false;
	}
};

IMPLEMENT_MODULE(FLiveLinkInterfaceModule, LiveLinkInterface);
