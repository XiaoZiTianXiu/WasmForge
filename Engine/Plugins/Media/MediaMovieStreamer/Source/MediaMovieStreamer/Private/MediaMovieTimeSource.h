// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "IMediaTimeSource.h"

struct FTimespan;


/**
 * Implements the a media time source that derives its time from the application's global time.
 */
class FMediaMovieTimeSource
	: public IMediaTimeSource
{
public:

	/** Virtual destructor. */
	virtual ~FMediaMovieTimeSource() = default;

public:

	//~ IMediaTimeSource interface

	virtual FTimespan GetTimecode() override;
};
