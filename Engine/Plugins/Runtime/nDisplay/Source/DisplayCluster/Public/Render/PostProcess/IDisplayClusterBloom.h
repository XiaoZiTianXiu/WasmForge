// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreTypes.h"
#include "Templates/SharedPointer.h"

/**
 * nDisplay's seamless bloom (Stage Settings > Bloom Settings): the maps of light its views read and their blurs. Every
 * viewport manager makes one of its own. Viewport managers that render the same frames of one root actor, such as a movie
 * render's one per cluster node, can share one instead (IDisplayClusterViewportManager::SetBloom), so each map and its
 * blurs are made once a frame for all of them. Game thread, unless noted.
 */
class IDisplayClusterBloom
{
public:
	virtual ~IDisplayClusterBloom() = default;

	/** Makes a bloom with no maps yet. Whoever makes one releases it. */
	static DISPLAYCLUSTER_API TSharedRef<IDisplayClusterBloom, ESPMode::ThreadSafe> Create();

	/**
	 * Releases the maps, their blurs and the map captures. Call it once the viewport managers that render with this bloom
	 * are done with it; a viewport manager releases only the bloom it made.
	 */
	virtual void Release() = 0;
};
