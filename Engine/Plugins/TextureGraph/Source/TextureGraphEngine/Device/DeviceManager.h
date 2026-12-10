// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "CoreMinimal.h"
#include "DeviceType.h"
#include "Profiling/StatGroup.h"
#include "Helper/Promise.h"
#include <memory>

#define UE_API TEXTUREGRAPHENGINE_API

class Device;
class Device_Mem;

using AsyncBool = cti::continuable<bool>;

class DeviceManager
{
private:
	Device*							Devices[(size_t)DeviceType::Count] = {};	/// The devices available within the system
	Device_Mem*						DefaultDevice = nullptr;					/// What is the default device on the system. This is always the CPU device

	UE_API void							InitDevices();
	UE_API void							ReleaseDevices();

public:
									UE_API DeviceManager();
	UE_API virtual							~DeviceManager();

	UE_API void							Update(float dt);
	UE_API AsyncBool						WaitForQueuedTasks(ENamedThreads::Type returnThread = ENamedThreads::UnusedAnchor);
	UE_API Device*							GetDevice(DeviceType type) const;
	UE_API Device*							GetDevice(size_t Index) const;

	//////////////////////////////////////////////////////////////////////////
	/// Inline functions
	//////////////////////////////////////////////////////////////////////////
	FORCEINLINE size_t				GetNumDevices() const { return (size_t)DeviceType::Count; }
	FORCEINLINE Device_Mem*			GetDefaultDevice() const { return DefaultDevice; }
};

typedef std::unique_ptr<DeviceManager> DeviceManagerPtr;

#undef UE_API
