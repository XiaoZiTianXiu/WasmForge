// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "NetworkingModule.h"
#include "Modules/ModuleManager.h"
#include "Interfaces/IPv4/IPv4Endpoint.h"


IMPLEMENT_MODULE(FNetworkingModule, Networking);


/* IModuleInterface interface
 *****************************************************************************/

void FNetworkingModule::StartupModule()
{
	FIPv4Endpoint::Initialize();
}


void FNetworkingModule::ShutdownModule()
{
}


bool FNetworkingModule::SupportsDynamicReloading()
{
	return false;
}
