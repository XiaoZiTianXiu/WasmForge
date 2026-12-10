// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Debug/CameraDebugBlock.h"

#if UE_GAMEPLAY_CAMERAS_DEBUG

namespace UE::Cameras
{

struct FCameraNodeEvaluationResult;

/**
 * A debug block that draws a camera pose location trail.
 */
class FCameraPoseLocationTrailDebugBlock : public FCameraDebugBlock
{
	UE_DECLARE_CAMERA_DEBUG_BLOCK(GAMEPLAYCAMERAS_API, FCameraPoseLocationTrailDebugBlock)

public:

	FCameraPoseLocationTrailDebugBlock();
	FCameraPoseLocationTrailDebugBlock(const FCameraNodeEvaluationResult& InResult);

protected:

	// FCameraDebugBlock interface.
	virtual void OnDebugDraw(const FCameraDebugBlockDrawParams& Params, FCameraDebugRenderer& Renderer) override;
	virtual void OnSerialize(FArchive& Ar) override;

private:

	void DrawCameraPoseLocationTrail(FCameraDebugRenderer& Renderer) const;

private:

	TArray<FVector3d> Trail;
};

}  // namespace UE::Cameras

#endif  // UE_GAMEPLAY_CAMERAS_DEBUG

