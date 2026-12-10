// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Module/TextureShareCallbacks.h"

#include "ITextureShare.h"
#include "ITextureShareAPI.h"
#include "ITextureShareCallbacks.h"

ITextureShareCallbacks& ITextureShareCallbacks::Get()
{
	static ITextureShareCallbacks& TSCallbacksAPI = ITextureShare::Get().GetTextureShareAPI().GetCallbacks();

	return TSCallbacksAPI;
}
