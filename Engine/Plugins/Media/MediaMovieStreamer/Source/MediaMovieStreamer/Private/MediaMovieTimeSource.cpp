// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MediaMovieTimeSource.h"

#include "HAL/PlatformTime.h"

FTimespan FMediaMovieTimeSource::GetTimecode()
{
	const double CurrentTime = FPlatformTime::Seconds();
	const FTimespan Timecode = FTimespan::FromSeconds(CurrentTime);

	return Timecode;
}
