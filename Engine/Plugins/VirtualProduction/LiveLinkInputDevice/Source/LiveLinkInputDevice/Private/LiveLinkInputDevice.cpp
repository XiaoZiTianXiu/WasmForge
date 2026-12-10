// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "LiveLinkInputDevice.h"

#define LOCTEXT_NAMESPACE "LiveLinkInputDeviceModule"

DEFINE_LOG_CATEGORY(LogLiveLinkInputDevice);

void FLiveLinkInputDeviceModule::StartupModule()
{
}

void FLiveLinkInputDeviceModule::ShutdownModule()
{
}

#undef LOCTEXT_NAMESPACE
	
IMPLEMENT_MODULE(FLiveLinkInputDeviceModule, LiveLinkInputDevice)