// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "LiveLinkGenericRecordingDevice.h"

TSubclassOf<ULiveLinkDeviceSettings> ULiveLinkGenericRecordingDevice::GetSettingsClass() const
{
	return SettingsClass ? SettingsClass : TSubclassOf<ULiveLinkDeviceSettings>(ULiveLinkGenericRecordingDeviceSettings::StaticClass());
}

FText ULiveLinkGenericRecordingDevice::GetDisplayName() const
{
	// Delegate to BlueprintNativeEvent version
	return GetDisplayNameHelper();
}

 EDeviceHealth ULiveLinkGenericRecordingDevice::GetDeviceHealth() const
{
	// Delegate to BlueprintNativeEvent version
	return GetDeviceHealthHelper();
}

FText ULiveLinkGenericRecordingDevice::GetHealthText() const
{
	// Delegate to BlueprintNativeEvent version
	return GetHealthTextHelper();
}

FText ULiveLinkGenericRecordingDevice::GetDisplayNameHelper_Implementation() const
{
	return FText::FromString(GetDeviceSettings()->DisplayName);
}

EDeviceHealth ULiveLinkGenericRecordingDevice::GetDeviceHealthHelper_Implementation() const
{
	return EDeviceHealth::Nominal;
}

FText ULiveLinkGenericRecordingDevice::GetHealthTextHelper_Implementation() const
{
	return FText::FromString(TEXT("OK"));
}

bool ULiveLinkGenericRecordingDevice::StartRecording_Implementation()
{
	bIsRecording = true;
	return true;
}

bool ULiveLinkGenericRecordingDevice::StopRecording_Implementation() 
{
	bIsRecording = false;
	return true;
}

bool ULiveLinkGenericRecordingDevice::IsRecording_Implementation() const
{
	return bIsRecording;
}


