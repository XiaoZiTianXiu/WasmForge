// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Input/DisplayClusterMediaInputViewportTile.h"

#include "DisplayClusterMediaHelpers.h"


FDisplayClusterMediaInputViewportTile::FDisplayClusterMediaInputViewportTile(
	const FString& InMediaId,
	const FString& InClusterNodeId,
	const FString& InViewportId,
	const FIntPoint& InTilePosition,
	UMediaSource* InMediaSource
)
	: FDisplayClusterMediaInputViewportBase(
		InMediaId,
		InClusterNodeId,
		DisplayClusterMediaHelpers::GenerateTileViewportName(InViewportId, InTilePosition),
		InMediaSource)
{
}
