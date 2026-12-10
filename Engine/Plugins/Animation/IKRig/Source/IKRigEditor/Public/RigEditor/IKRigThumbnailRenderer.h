// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "UObject/ObjectMacros.h"
#include "ThumbnailRendering/SkeletalMeshThumbnailRenderer.h"
#include "IKRigThumbnailRenderer.generated.h"

class FCanvas;
class FRenderTarget;

// this thumbnail renderer displays a given IK Rig in the asset icon
UCLASS(config=Editor, MinimalAPI)
class UIKRigThumbnailRenderer : public USkeletalMeshThumbnailRenderer
{
	GENERATED_BODY()

	// Begin UThumbnailRenderer Object
	IKRIGEDITOR_API virtual bool CanVisualizeAsset(UObject* Object) override;
	IKRIGEDITOR_API virtual void Draw(UObject* Object, int32 X, int32 Y, uint32 Width, uint32 Height, FRenderTarget*, FCanvas* Canvas, bool bAdditionalViewFamily) override;
	IKRIGEDITOR_API virtual EThumbnailRenderFrequency GetThumbnailRenderFrequency(UObject* Object) const override;
	// End UThumbnailRenderer Object

private:
	USkeletalMesh* GetPreviewMeshFromRig(UObject* Object) const;
};

