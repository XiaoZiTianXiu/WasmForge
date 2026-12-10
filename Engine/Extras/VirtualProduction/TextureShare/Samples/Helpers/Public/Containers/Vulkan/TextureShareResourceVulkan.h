// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once
#include "ITextureShareResource.h"
#include "Containers/Resource/TextureShareCustomResource.h"
// Not implemented

/**
 * Vulkan texture resource container
 */
struct FTextureShareResourceVulkan
	: public  ITextureShareResource
	, public FTextureShareCustomResource
{
public:
	//Not implemented
	FTextureShareResourceVulkan() = default;

	virtual ~FTextureShareResourceVulkan()
	{
		Release();
	}

	virtual ETextureShareDeviceType GetDeviceType() const override
	{
		return ETextureShareDeviceType::Vulkan;
	}

	virtual bool IsValid() const override
	{
		return false;
	}

	virtual const void* Ptr() const override
	{
		return this;
	}

	virtual void* Ptr() override
	{
		return this;
	}

	void Release()
	{
		// Not implemented
	}

public:
	// Not implemented
};
