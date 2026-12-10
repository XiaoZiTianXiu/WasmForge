// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "Containers/UnrealString.h"
#include "Internationalization/Text.h"
#include "Templates/SharedPointer.h"
#include "UObject/NameTypes.h"

class ITmvMediaDemuxer;

/**
 * Interface for an ITmvMediaDemuxer factory.
 */
class ITmvMediaDemuxerFactory
{
public:
	virtual ~ITmvMediaDemuxerFactory() = default;

	/** Returns the name of this demuxer implementation. */
	virtual FName GetName() const = 0;

	/** Returns the display name of this demuxer implementation. */
	virtual FText GetDisplayName() const = 0;

	/**
	 * Return the list of container format identifiers this factory supports.
	 * Ex: "mp4", "fmp4", "mov"
	 */
	virtual TArray<FString> GetSupportedContainerFormats() const = 0;

	/**
	 * Creates a demuxer instance.
	 * @return Created demuxer, or null if failed.
	 */
	virtual TSharedPtr<ITmvMediaDemuxer, ESPMode::ThreadSafe> CreateDemuxer() = 0;
};
