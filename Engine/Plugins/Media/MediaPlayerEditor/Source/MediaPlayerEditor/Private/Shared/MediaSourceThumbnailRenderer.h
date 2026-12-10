// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "ThumbnailRendering/TextureThumbnailRenderer.h"

#include "MediaSourceThumbnailRenderer.generated.h"

class UTexture;

/**
 * Renders thumbnails for media sources.
 */
UCLASS()
class UMediaSourceThumbnailRenderer : public UTextureThumbnailRenderer
{
	GENERATED_BODY()

public:

	// UThumbnailRenderer interface.
	virtual bool CanVisualizeAsset(UObject* Object) override;
	virtual void GetThumbnailSize(UObject* Object, float Zoom, uint32& OutWidth, uint32& OutHeight) const override;
	virtual void Draw(UObject* Object, int32 X, int32 Y, uint32 Width, uint32 Height, FRenderTarget*, FCanvas* Canvas, bool bAdditionalViewFamily) override;

protected:

	/**
	 * Gets the thumnbail from the object if the object is a media source.
	 */
	virtual UTexture* GetThumbnailTextureFromObject(UObject* Object) const;

};
