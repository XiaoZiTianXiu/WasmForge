// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Input/DisplayClusterMediaInputViewportBase.h"


/**
 * Viewport input adapter (full frame)
 */
class FDisplayClusterMediaInputViewportFull
	: public FDisplayClusterMediaInputViewportBase
{
public:
	FDisplayClusterMediaInputViewportFull(
		const FString& MediaId,
		const FString& ClusterNodeId,
		const FString& ViewportId,
		UMediaSource* MediaSource
	);
};
