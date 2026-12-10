// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "SlateNativeTextureResource.h"
#include "Textures/SlateShaderResource.h"
#include "Slate/SlateTextures.h"

FSlateDynamicTextureResource::FSlateDynamicTextureResource(FSlateTexture2DRHIRef* ExistingTexture)
	: Proxy(new FSlateShaderResourceProxy)
	, RHIRefTexture(ExistingTexture != NULL ? ExistingTexture : new FSlateTexture2DRHIRef(NULL, 0, 0))
{
	Proxy->Resource = RHIRefTexture;
}

FSlateDynamicTextureResource::~FSlateDynamicTextureResource()
{
	if(Proxy)
	{
		delete Proxy;
	}

	if(RHIRefTexture)
	{
		delete RHIRefTexture;
	}
}
