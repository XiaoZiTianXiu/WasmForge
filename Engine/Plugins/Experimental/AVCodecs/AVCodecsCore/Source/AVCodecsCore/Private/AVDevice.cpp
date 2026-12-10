// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AVDevice.h"

TSharedRef<FAVDevice>& FAVDevice::GetHardwareDevice(int32 Index)
{
	static TArray<TSharedRef<FAVDevice>> Devices;

	if (Devices.Num() <= Index)
	{
		Devices.EmplaceAt(Index, MakeShared<FAVDevice>());
	}
	
	return Devices[Index];
}

TSharedRef<FAVDevice>& FAVDevice::GetSoftwareDevice()
{
	static TSharedRef<FAVDevice> Device = MakeShared<FAVDevice>();
	return Device;
}
