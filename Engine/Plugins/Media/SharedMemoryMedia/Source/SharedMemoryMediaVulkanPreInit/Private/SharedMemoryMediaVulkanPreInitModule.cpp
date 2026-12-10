// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Modules/ModuleManager.h"
#include "IVulkanDynamicRHI.h"

class FSharedMemoryMediaVulkanPreInitModule : public IModuleInterface
{
public:
	virtual void StartupModule() override
	{
		// Optional: the RHI only enables this on devices that advertise support. Register before device creation.
		Extensions.Add(MakeShared<FVulkanRHIExternalDeviceExtensionBase>(VK_EXT_EXTERNAL_MEMORY_HOST_EXTENSION_NAME));
		IVulkanDynamicRHI::AddEnabledDeviceExtensionsAndLayers(Extensions, {});
	}
private:
	// The RHI retains pointers to ExtensionName after device creation, so keep the descriptors alive.
	TArray<TSharedRef<FVulkanRHIExternalDeviceExtensionBase>> Extensions;
};

IMPLEMENT_MODULE(FSharedMemoryMediaVulkanPreInitModule, SharedMemoryMediaVulkanPreInit)
