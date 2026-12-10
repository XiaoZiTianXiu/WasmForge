// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Assets/MediaSequenceInfo.h"
#include "CoreTypes.h"

/**
 * Implemented by players delivering tiles and/or mip levels.
 *
 * Note: Engine-internal. See MediaSequenceInfo.h for the visibility rationale.
 */
class IMediaTiledSequence
{
public:
	virtual ~IMediaTiledSequence() = default;

	/**
	 * Describe the sequence carried by one video track. Game thread only.
	 *
	 * @param InTrackIndex Video track to describe, indexed as in IMediaTracks.
	 * @param OutSequenceInfo Receives the description.
	 * @return false if that track does not exist or carries no open sequence.
	 */
	virtual bool GetSequenceInfo(int32 InTrackIndex, FMediaSequenceInfo& OutSequenceInfo) const = 0;
};
