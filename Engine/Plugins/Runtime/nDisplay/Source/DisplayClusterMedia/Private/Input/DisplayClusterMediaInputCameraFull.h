// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Input/DisplayClusterMediaInputCameraBase.h"


/**
 * Camera input adapter (full frame)
 */
class FDisplayClusterMediaInputCameraFull
	: public FDisplayClusterMediaInputCameraBase
{
public:

	FDisplayClusterMediaInputCameraFull(
		const FString& MediaId,
		const FString& ClusterNodeId,
		const FString& CameraId,
		UMediaSource* MediaSource
	);
};
