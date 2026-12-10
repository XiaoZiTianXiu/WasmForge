// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once
#include "Containers/TextureShareSDKContainers.h"

/**
 * Abstract Render Device Context Container
 */
struct ITextureShareDeviceContext
{
	virtual ~ITextureShareDeviceContext() = default;

	virtual ETextureShareDeviceType GetDeviceType() const = 0;

	virtual bool IsValid() const = 0;

	// return pointer to class implementation
	virtual const void* Ptr() const = 0;
	virtual void* Ptr() = 0;
};
