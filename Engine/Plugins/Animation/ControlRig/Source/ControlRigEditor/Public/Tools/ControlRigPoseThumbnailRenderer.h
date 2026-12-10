// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

/**
 * This thumbnail renderer displays a given Control Rig Pose Asset
 */

#pragma once

#include "CoreMinimal.h"
#include "UObject/ObjectMacros.h"
#include "ThumbnailRendering/SkeletalMeshThumbnailRenderer.h"
#include "Tools/ControlRigPose.h"
#include "ControlRigPoseThumbnailRenderer.generated.h"

class FCanvas;
class FRenderTarget;
class FControlRigPoseThumbnailScene;

UCLASS(config = Editor, MinimalAPI)
class UControlRigPoseThumbnailRenderer : public UDefaultSizedThumbnailRenderer
{
	GENERATED_UCLASS_BODY()

	// Begin UThumbnailRenderer Object
	virtual bool CanVisualizeAsset(UObject* Object) override;
	virtual void Draw(UObject* Object, int32 X, int32 Y, uint32 Width, uint32 Height, FRenderTarget*, FCanvas* Canvas, bool bAdditionalViewFamily) override;
	// End UThumbnailRenderer Object

	// UObject Implementation
	virtual void BeginDestroy() override;
	// End UObject Implementation

private:
	FControlRigPoseThumbnailScene* ThumbnailScene;
protected:
	UControlRigPoseAsset* ControlRigPoseAsset;
};
