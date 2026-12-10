// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "LocationServicesAndroidImplModule.h"
#include "LocationServicesAndroidImpl.h"
#include "LocationServicesBPLibrary.h"

IMPLEMENT_MODULE(FLocationServicesAndroidImplModule, LocationServicesAndroidImpl)

void FLocationServicesAndroidImplModule::StartupModule()
{
	ImplInstance = NewObject<ULocationServicesAndroidImpl>();
	ULocationServices::SetLocationServicesImpl(ImplInstance);
}

void FLocationServicesAndroidImplModule::ShutdownModule()
{
	ULocationServices::ClearLocationServicesImpl();
	ImplInstance = NULL;
}