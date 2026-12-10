// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once
#include "Containers/UnrealEngine/TextureShareSDKUnrealEngineArray.h"
#include "Containers/UnrealEngine/TextureShareSDKUnrealEngineContainers.h"
#include "Containers/UnrealEngine/TextureShareSDKUnrealEngineEnums_PixelFormat.h"
#include "Containers/UnrealEngine/TextureShareSDKUnrealEngineMath.h"
#include "Containers/UnrealEngine/TextureShareSDKUnrealEngineString.h"

#include "Containers/TextureShareCoreEnums.h"
#include "Containers/TextureShareCoreContainers.h"

#include "Containers/TextureShareCoreContainers_DeviceD3D11.h"
#include "Containers/TextureShareCoreContainers_DeviceD3D12.h"
#include "Containers/TextureShareCoreContainers_DeviceVulkan.h"

#ifndef TEXTURESHARESDK_API

// Support SDK user side DLL functions import
#define TEXTURESHARESDK_API __declspec(dllimport)

#endif
