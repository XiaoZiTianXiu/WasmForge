// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once
#include "Core/ResourcesCache/TextureShareCoreResourcesCacheItem.h"
#include "Containers/TextureShareCoreContainers_DeviceVulkan.h"

/**
 * Vulkan renderer resource container
 */
class FTextureShareCoreVulkanResourcesCacheItem
	: public FTextureShareCoreResourcesCacheItem
{
public:
	// Create shared resource
	FTextureShareCoreVulkanResourcesCacheItem(const FTextureShareDeviceVulkanContext& InDeviceVulkanContext, const FTextureShareDeviceVulkanResource& InVulkanResource, const FTextureShareCoreResourceDesc& InResourceDesc, const void* InSecurityAttributes);

	// Open shared resource
	FTextureShareCoreVulkanResourcesCacheItem(const FTextureShareDeviceVulkanContext& InDeviceVulkanContext, const FTextureShareCoreResourceHandle& InResourceHandle);

	virtual ~FTextureShareCoreVulkanResourcesCacheItem();

	virtual void* GetNativeResource() const override
	{
		return VulkanResource.GetNativeResourcePtr();
	}

public:
	const FTextureShareDeviceVulkanContext DeviceVulkanContext;

	// Opened from Handle resources released
	bool bNeedReleaseVulkanResource = false;
	FTextureShareDeviceVulkanResource VulkanResource;
};
