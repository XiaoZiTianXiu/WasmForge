// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Input/DisplayClusterMediaInputCameraFull.h"

#include "DisplayClusterMediaHelpers.h"


FDisplayClusterMediaInputCameraFull::FDisplayClusterMediaInputCameraFull(
	const FString& InMediaId,
	const FString& InClusterNodeId,
	const FString& InCameraId,
	UMediaSource* InMediaSource
)
	: FDisplayClusterMediaInputCameraBase(
		InMediaId,
		InClusterNodeId,
		InCameraId,
		DisplayClusterMediaHelpers::GenerateICVFXViewportName(InClusterNodeId, InCameraId),
		InMediaSource)
{
}
