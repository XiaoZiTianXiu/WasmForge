// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#include "DirectLinkModule.h"

#include "DirectLinkEndpoint.h"
#include "DirectLinkLog.h"

#include "Modules/ModuleInterface.h"
#include "Modules/ModuleManager.h"

IMPLEMENT_MODULE(FDirectLinkModule, DirectLink);


void FDirectLinkModule::StartupModule()
{
	DirectLink::ValidateCommunicationStatus();
}


