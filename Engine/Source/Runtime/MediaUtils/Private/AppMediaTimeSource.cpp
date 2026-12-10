// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AppMediaTimeSource.h"
#include "MediaUtilsPrivate.h"

#include "Misc/App.h"
#include "Misc/Timespan.h"

/** Declares a log category for this module. */
DECLARE_LOG_CATEGORY_CLASS(LogMediaTimeSource, Log, All);

/* IMediaTimeSource interface 
 *****************************************************************************/

FTimespan FAppMediaTimeSource::GetTimecode()
{
	const double CurrentTime = FApp::GetGameTime();
	const FTimespan Timecode = FTimespan::FromSeconds(CurrentTime);

	UE_LOGF(LogMediaTimeSource, VeryVerbose, "AppMediaTimeSource: Time %.10f, Delta %.10f, Timecode %ls", CurrentTime, FApp::GetDeltaTime(), *Timecode.ToString(TEXT("%h:%m:%s.%t")));

	return Timecode;
}
