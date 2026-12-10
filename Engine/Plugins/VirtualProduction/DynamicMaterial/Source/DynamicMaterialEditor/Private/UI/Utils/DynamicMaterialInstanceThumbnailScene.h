// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "ThumbnailHelpers.h"

#include "Math/MathFwd.h"

class AStaticMeshActor;
class UDynamicMaterialInstance;

class FDynamicMaterialInstanceThumbnailScene : public FThumbnailPreviewScene
{
public:
	FDynamicMaterialInstanceThumbnailScene();

	/** Sets the static mesh to render with. */
	void SetStaticMesh(UStaticMesh* InStaticMesh);

	/** Sets the Material Instance used on the mesh. */
	void SetDynamicMaterialInstance(UDynamicMaterialInstance* InMaterialInstance);

protected:
	//~ Begin FThumbnailPreviewScene
	virtual void GetViewMatrixParameters(const float InFOVDegrees, FVector& OutOrigin, float& OutOrbitPitch, 
		float& OutOrbitYaw, float& OutOrbitZoom) const override;
	//~ End FThumbnailPreviewScene

private:
	AStaticMeshActor* PreviewActor;
	UDynamicMaterialInstance* MaterialInstance;
};
