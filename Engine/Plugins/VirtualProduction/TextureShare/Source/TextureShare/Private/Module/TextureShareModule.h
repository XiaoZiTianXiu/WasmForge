// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once
#include "ITextureShare.h"

/**
 * TextureShare module impl
 */
class FTextureShareModule
	: public ITextureShare
{
public:
	FTextureShareModule();
	virtual ~FTextureShareModule();

public:
	// IModuleInterface
	virtual void StartupModule() override;
	virtual void ShutdownModule() override;
	//~IModuleInterface

public:
	// ITextureShare
	virtual class ITextureShareAPI& GetTextureShareAPI() override;
	//~ITextureShare

private:
	TUniquePtr<class FTextureShareAPI> TextureShareAPI;

private:
#if WITH_EDITOR
	void RegisterSettings_Editor();
	void UnregisterSettings_Editor();
#endif
};
