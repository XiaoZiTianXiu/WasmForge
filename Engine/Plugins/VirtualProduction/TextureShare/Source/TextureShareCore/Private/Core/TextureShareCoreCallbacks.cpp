// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Core/TextureShareCoreCallbacks.h"

#include "ITextureShareCore.h"
#include "ITextureShareCoreAPI.h"
#include "ITextureShareCoreCallbacks.h"

ITextureShareCoreCallbacks& ITextureShareCoreCallbacks::Get()
{
	static ITextureShareCoreCallbacks& TSCallbacksAPI = ITextureShareCore::Get().GetTextureShareCoreAPI().GetCallbacks();

	return TSCallbacksAPI;
}
