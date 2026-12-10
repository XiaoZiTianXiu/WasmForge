// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "TextureShareCoreLogDefines.h"

#if UE_BUILD_SHIPPING
DECLARE_LOG_CATEGORY_EXTERN(LogTextureShareCore, Warning, Warning);
DECLARE_LOG_CATEGORY_EXTERN(LogTextureShareCoreD3D, Warning, Warning);
DECLARE_LOG_CATEGORY_EXTERN(LogTextureShareCoreWindows, Warning, Warning);
DECLARE_LOG_CATEGORY_EXTERN(LogTextureShareCoreObject, Warning, Warning);
DECLARE_LOG_CATEGORY_EXTERN(LogTextureShareCoreObjectSync, Warning, Warning);
DECLARE_LOG_CATEGORY_EXTERN(LogTextureShareCoreProxyObjectSync, Warning, Warning);
#else
DECLARE_LOG_CATEGORY_EXTERN(LogTextureShareCore, Log, All);
DECLARE_LOG_CATEGORY_EXTERN(LogTextureShareCoreD3D, Log, All);
DECLARE_LOG_CATEGORY_EXTERN(LogTextureShareCoreWindows, Log, All);
DECLARE_LOG_CATEGORY_EXTERN(LogTextureShareCoreObject, Log, All);
DECLARE_LOG_CATEGORY_EXTERN(LogTextureShareCoreObjectSync, Log, All);
DECLARE_LOG_CATEGORY_EXTERN(LogTextureShareCoreProxyObjectSync, Log, All);
#endif
