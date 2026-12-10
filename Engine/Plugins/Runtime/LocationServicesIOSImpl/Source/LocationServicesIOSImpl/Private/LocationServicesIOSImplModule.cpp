// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "LocationServicesIOSImplModule.h"
#include "LocationServicesIOSImpl.h"
#include "LocationServicesBPLibrary.h"

IMPLEMENT_MODULE(FLocationServicesIOSImplModule, LocationServicesIOSImpl)

void FLocationServicesIOSImplModule::StartupModule()
{
	ImplInstance = NewObject<ULocationServicesIOSImpl>();
	ULocationServices::SetLocationServicesImpl(ImplInstance);
}

void FLocationServicesIOSImplModule::ShutdownModule()
{
	ULocationServices::ClearLocationServicesImpl();
	
	ImplInstance = NULL;
}