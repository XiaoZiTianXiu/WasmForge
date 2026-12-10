// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Input/DisplayClusterMediaInputCameraTile.h"

#include "DisplayClusterMediaHelpers.h"


FDisplayClusterMediaInputCameraTile::FDisplayClusterMediaInputCameraTile(
	const FString& InMediaId,
	const FString& InClusterNodeId,
	const FString& InCameraId,
	const FIntPoint& InTilePosition,
	UMediaSource* InMediaSource
)
	: FDisplayClusterMediaInputCameraBase(
		InMediaId,
		InClusterNodeId,
		InCameraId,
		DisplayClusterMediaHelpers::GenerateICVFXTileViewportName(InClusterNodeId, InCameraId, InTilePosition),
		InMediaSource)
{
}
