// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Common/DisplayClusterMediaCameraCommon.h"
#include "Input/DisplayClusterMediaInputViewportBase.h"

class UDisplayClusterICVFXCameraComponent;


/**
 * Base camera input adapter
 */
class FDisplayClusterMediaInputCameraBase
	: public FDisplayClusterMediaInputViewportBase
	, public FDisplayClusterMediaCameraCommon
{
public:

	FDisplayClusterMediaInputCameraBase(
		const FString& MediaId,
		const FString& ClusterNodeId,
		const FString& CameraId,
		const FString& CameraViewportId,
		UMediaSource* MediaSource
	);

protected:

	/** Updates late OCIO state */
	virtual void UpdateLateOCIOState(const IDisplayClusterViewport* Viewport) override;
};
