// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#include "LiveLinkGenericRecordingDeviceModule.h"

#define LOCTEXT_NAMESPACE "FLiveLinkGenericRecordingDeviceModule"

void FLiveLinkGenericRecordingDeviceModule::StartupModule()
{
	UE_LOGF(LogTemp, Verbose, "LiveLinkGenericRecordingDevice module started");
}

void FLiveLinkGenericRecordingDeviceModule::ShutdownModule()
{
	UE_LOGF(LogTemp, Verbose, "LiveLinkGenericRecordingDevice module shutdown");
}

#undef LOCTEXT_NAMESPACE

IMPLEMENT_MODULE(FLiveLinkGenericRecordingDeviceModule, LiveLinkGenericRecordingDevice)
