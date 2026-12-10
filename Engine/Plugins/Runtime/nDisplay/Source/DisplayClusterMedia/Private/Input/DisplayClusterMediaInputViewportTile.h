// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Input/DisplayClusterMediaInputViewportBase.h"


/**
 * Viewport input adapter (tile)
 */
class FDisplayClusterMediaInputViewportTile
	: public FDisplayClusterMediaInputViewportBase
{
public:
	FDisplayClusterMediaInputViewportTile(
		const FString& MediaId,
		const FString& ClusterNodeId,
		const FString& ViewportId,
		const FIntPoint& TilePosition,
		UMediaSource* MediaSource
	);
};
